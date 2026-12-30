// metal_probe.m
// AT01 (device identity) + AT02 (offscreen Metal render & readback verification).
// Clean-room implementation written from public Apple Metal / IOKit API documentation.
// Does NOT use or derive from NootRX or NootedRed code.
//
// Build (macOS, Xcode Command Line Tools):
//   clang -arch x86_64 -O2 -fobjc-arc -mmacosx-version-min=12.1 \
//     -framework Foundation -framework Metal -framework IOKit \
//     metal_probe.m -o metal_probe
//
// Exit codes:
//   0  PASS (or --list-only target matched uniquely)
//   2  target GPU not found or not uniquely identifiable (NEVER falls back to another GPU)
//   3  Metal pipeline creation, command execution error, or GPU timeout
//   4  pixel comparison failed against expected image
//   5  negative-control check failed (detector failed to flag a deliberately wrong reference)
//   6  invalid arguments or I/O failure
//
// Examples:
//   ./metal_probe --list-only --out ./out
//   ./metal_probe --run-at02 --out ./out                         # default target PCI 1002:743F
//   ./metal_probe --run-at02 --subsys 1eae:6401 --rev 0xc1 --out ./out
//   ./metal_probe --registry-id 4294971234 --out ./out           # explicit registryID (disambiguation)

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <mach/mach_time.h>

static const NSUInteger kWidth = 256;
static const NSUInteger kHeight = 256;
static const NSTimeInterval kTimeoutSeconds = 15.0;

typedef struct {
    uint32_t seed;
    uint32_t groupIndex;
    uint32_t pad[6];
} PatternUniforms;

static uint32_t Hash32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

static NSString *const kShaderSource = @
"#include <metal_stdlib>\n"
"using namespace metal;\n"
"struct VOut { float4 position [[position]]; };\n"
"vertex VOut vs_main(uint vid [[vertex_id]]) {\n"
"    float2 p = float2((vid << 1) & 2, vid & 2) * 2.0f - 1.0f;\n"
"    VOut o; o.position = float4(p, 0.0f, 1.0f); return o;\n"
"}\n"
"struct U { uint seed; uint groupIndex; uint pad[6]; };\n"
"uint hash32(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }\n"
"fragment float4 fs_main(VOut in [[stage_in]], constant U &u [[buffer(0)]]) {\n"
"    uint2 p = uint2(floor(in.position.xy));\n"
"    uint v = hash32(p.x * 1973u ^ p.y * 9277u ^ u.seed);\n"
"    float b = float((v >> 0) & 0xFFu) / 255.0f;\n"
"    float g = float((v >> 8) & 0xFFu) / 255.0f;\n"
"    float r = float((v >> 16) & 0xFFu) / 255.0f;\n"
"    return float4(r, g, b, 1.0f);\n"
"}\n";

static void ExpectedBGRA(uint32_t seed, uint8_t *out, size_t outLen) {
    if (outLen < kWidth * kHeight * 4) return;
    for (NSUInteger y = 0; y < kHeight; y++) {
        for (NSUInteger x = 0; x < kWidth; x++) {
            uint32_t v = Hash32((uint32_t)x * 1973u ^ (uint32_t)y * 9277u ^ seed);
            size_t idx = (y * kWidth + x) * 4;
            out[idx + 0] = (uint8_t)(v & 0xFFu);          // B
            out[idx + 1] = (uint8_t)((v >> 8) & 0xFFu);   // G
            out[idx + 2] = (uint8_t)((v >> 16) & 0xFFu);  // R
            out[idx + 3] = 255u;                          // A
        }
    }
}

static NSNumber *ReadUInt32Property(io_registry_entry_t entry, CFStringRef key) {
    CFTypeRef ref = IORegistryEntryCreateCFProperty(entry, key, kCFAllocatorDefault, 0);
    if (!ref) return nil;
    NSNumber *num = nil;
    if (CFGetTypeID(ref) == CFDataGetTypeID()) {
        NSData *data = (__bridge NSData *)ref;
        if (data.length >= 2 && data.length <= 8) {
            uint32_t v = 0;
            [data getBytes:&v length:MIN((NSUInteger)4, data.length)];
            num = @(v);
        }
    } else if (CFGetTypeID(ref) == CFNumberGetTypeID()) {
        num = @([(__bridge NSNumber *)ref unsignedIntValue]);
    }
    CFRelease(ref);
    return num;
}

static NSString *EntryClassName(io_registry_entry_t entry) {
    io_name_t cls = {0};
    if (IOObjectGetClass(entry, cls) == KERN_SUCCESS) return [NSString stringWithUTF8String:cls];
    return @"unknown";
}

static NSString *EntryName(io_registry_entry_t entry) {
    io_name_t nm = {0};
    if (IORegistryEntryGetName(entry, nm) == KERN_SUCCESS) return [NSString stringWithUTF8String:nm];
    return @"unknown";
}

// Walk up IOService plane from the Metal device registryID to locate PCI config identity.
static NSDictionary *LookupPCIFromRegistryID(uint64_t registryID, NSString **chainOut) {
    NSMutableDictionary *result = [@{
        @"found": @NO,
        @"pciVendorId": [NSNull null],
        @"pciDeviceId": [NSNull null],
        @"subsystemVendorId": [NSNull null],
        @"subsystemDeviceId": [NSNull null],
        @"revision": [NSNull null],
        @"ioRegistryPathClasses": @[]
    } mutableCopy];

    io_service_t entry = IOServiceGetMatchingService(kIOMainPortDefault, IORegistryEntryIDMatching(registryID));
    if (!entry) return result;

    NSMutableArray<NSString *> *chain = [NSMutableArray array];
    NSNumber *ven = nil, *dev = nil, *subVen = nil, *subDev = nil, *rev = nil;

    for (int depth = 0; depth < 10 && entry; depth++) {
        NSString *cls = EntryClassName(entry);
        NSString *nm = EntryName(entry);
        [chain addObject:[NSString stringWithFormat:@"%@ (%@)", cls, nm]];

        NSNumber *v = ReadUInt32Property(entry, CFSTR("vendor-id"));
        NSNumber *d = ReadUInt32Property(entry, CFSTR("device-id"));
        if (!ven && v) ven = v;
        if (!dev && d) dev = d;
        if (!rev) rev = ReadUInt32Property(entry, CFSTR("revision-id"));
        if (!subVen) subVen = ReadUInt32Property(entry, CFSTR("subsystem-vendor-id"));
        if (!subDev) subDev = ReadUInt32Property(entry, CFSTR("subsystem-id"));

        // IOPCIDevice also exposes the PCI config words via "IODeviceMemory"/config, but
        // device-id / vendor-id properties on IOPCIDevice are standard 32-bit LE values.
        if (ven && dev && ([cls containsString:@"IOPCIDevice"] || ([ven unsignedIntValue] != 0 && [ven unsignedIntValue] <= 0xFFFF))) {
            if ([ven unsignedIntValue] <= 0xFFFF && [dev unsignedIntValue] <= 0xFFFF) {
                result[@"found"] = @YES;
                break;
            }
        }

        io_registry_entry_t parent = 0;
        kern_return_t kr = IORegistryEntryGetParentEntry(entry, kIOServicePlane, &parent);
        IOObjectRelease(entry);
        entry = (kr == KERN_SUCCESS) ? parent : 0;
    }
    if (entry) IOObjectRelease(entry);

    result[@"ioRegistryPathClasses"] = chain;
    if (ven && [ven unsignedIntValue] <= 0xFFFF) result[@"pciVendorId"] = ven;
    if (dev && [dev unsignedIntValue] <= 0xFFFF) result[@"pciDeviceId"] = dev;
    if (subVen && [subVen unsignedIntValue] <= 0xFFFF) result[@"subsystemVendorId"] = subVen;
    if (subDev && [subDev unsignedIntValue] <= 0xFFFF) result[@"subsystemDeviceId"] = subDev;
    if (rev && [rev unsignedIntValue] <= 0xFFFF) result[@"revision"] = rev;
    if (chainOut) *chainOut = [chain componentsJoinedByString:@" -> "];
    return result;
}

static BOOL WritePPM(NSString *path, const uint8_t *bgra, size_t bytes) {
    if (bytes < kWidth * kHeight * 4) return NO;
    NSMutableData *buf = [NSMutableData data];
    NSString *hdr = [NSString stringWithFormat:@"P6\n%lu %lu\n255\n", (unsigned long)kWidth, (unsigned long)kHeight];
    [buf appendData:[hdr dataUsingEncoding:NSASCIIStringEncoding]];
    uint8_t rgb[kWidth * kHeight * 3];
    for (NSUInteger i = 0, j = 0; i < kWidth * kHeight; i++, j += 4) {
        rgb[i * 3 + 0] = bgra[j + 2];
        rgb[i * 3 + 1] = bgra[j + 1];
        rgb[i * 3 + 2] = bgra[j + 0];
    }
    [buf appendBytes:rgb length:sizeof(rgb)];
    return [buf writeToFile:path atomically:NO];
}

static NSDictionary *CompareImages(const uint8_t *actual, const uint8_t *expected, int tolerance,
                                   NSUInteger *mismatchPixels, NSUInteger *maxDiff) {
    NSUInteger bad = 0;
    NSUInteger md = 0;
    NSUInteger firstIndex = NSNotFound;
    for (NSUInteger i = 0; i < kWidth * kHeight; i++) {
        BOOL pixBad = NO;
        for (int c = 0; c < 4; c++) {
            int d = (int)actual[i * 4 + c] - (int)expected[i * 4 + c];
            if (d < 0) d = -d;
            if ((NSUInteger)d > (NSUInteger)md) md = (NSUInteger)d;
            if (d > tolerance) pixBad = YES;
        }
        if (pixBad) {
            bad++;
            if (firstIndex == NSNotFound) firstIndex = i;
        }
    }
    if (mismatchPixels) *mismatchPixels = bad;
    if (maxDiff) *maxDiff = md;
    return @{
        @"mismatchPixels": @(bad),
        @"maxChannelDiff": @(md),
        @"firstMismatchPixelXY": (firstIndex == NSNotFound ? @"none" : [NSString stringWithFormat:@"%lu,%lu",
                                     (unsigned long)(firstIndex % kWidth), (unsigned long)(firstIndex / kWidth)])
    };
}

static NSString *JsonHex(uint64_t v) {
    return [NSString stringWithFormat:@"0x%llx", (unsigned long long)v];
}

int main(int argc, const char *argv[]) {
    @autoreleasepool {
        uint64_t expectedVendor = 0x1002, expectedDevice = 0x743F;
        uint64_t subVen = 0, subDev = 0;
        BOOL checkSubsys = NO, checkRev = NO;
        uint64_t expectedRev = 0, explicitRegistryID = 0;
        BOOL listOnly = YES;
        NSString *outDir = @"./metal_probe_out";
        int tolerance = 0;

        __block int i = 1;
        for (; i < argc; i++) {
            NSString *arg = [NSString stringWithUTF8String:argv[i]];
            NSString *(^next)(void) = ^NSString *{
                return (i + 1 < argc) ? [NSString stringWithUTF8String:argv[++i]] : nil;
            };
            if ([arg isEqualToString:@"--list-only"]) {
                listOnly = YES;
            } else if ([arg isEqualToString:@"--run-at02"]) {
                listOnly = NO;
            } else if ([arg isEqualToString:@"--out"]) {
                NSString *v = next(); if (!v) return 6; outDir = v;
            } else if ([arg isEqualToString:@"--pci"]) {
                NSString *v = next(); if (!v) return 6;
                NSArray *parts = [v componentsSeparatedByString:@":"];
                if (parts.count != 2) return 6;
                expectedVendor = strtoull([parts[0] UTF8String], NULL, 16);
                expectedDevice = strtoull([parts[1] UTF8String], NULL, 16);
            } else if ([arg isEqualToString:@"--subsys"]) {
                NSString *v = next(); if (!v) return 6;
                NSArray *parts = [v componentsSeparatedByString:@":"];
                if (parts.count != 2) return 6;
                subVen = strtoull([parts[0] UTF8String], NULL, 16);
                subDev = strtoull([parts[1] UTF8String], NULL, 16);
                checkSubsys = YES;
            } else if ([arg isEqualToString:@"--rev"]) {
                NSString *v = next(); if (!v) return 6;
                expectedRev = strtoull([v UTF8String], NULL, 16);
                checkRev = YES;
            } else if ([arg isEqualToString:@"--registry-id"]) {
                NSString *v = next(); if (!v) return 6;
                explicitRegistryID = strtoull([v UTF8String], NULL, 0);
            } else if ([arg isEqualToString:@"--tolerance"]) {
                NSString *v = next(); if (!v) return 6;
                tolerance = MAX(0, MIN(255, [v intValue]));
            } else {
                fprintf(stderr, "Unknown argument: %s\n", argv[i]);
                return 6;
            }
        }

        [[NSFileManager defaultManager] createDirectoryAtPath:outDir withIntermediateDirectories:YES attributes:nil error:nil];

        NSArray<id<MTLDevice>> *all = MTLCopyAllDevices();
        NSMutableArray<NSDictionary *> *deviceReports = [NSMutableArray array];
        NSMutableArray<id<MTLDevice>> *candidates = [NSMutableArray array];

        for (id<MTLDevice> d in all) {
            uint64_t regID = d.registryID;
            NSDictionary *pci = LookupPCIFromRegistryID(regID, nil);
            NSNumber *vNum = ([pci[@"pciVendorId"] isKindOfClass:[NSNull class]] ? nil : pci[@"pciVendorId"]);
            NSNumber *dNum = ([pci[@"pciDeviceId"] isKindOfClass:[NSNull class]] ? nil : pci[@"pciDeviceId"]);
            NSNumber *svNum = ([pci[@"subsystemVendorId"] isKindOfClass:[NSNull class]] ? nil : pci[@"subsystemVendorId"]);
            NSNumber *sdNum = ([pci[@"subsystemDeviceId"] isKindOfClass:[NSNull class]] ? nil : pci[@"subsystemDeviceId"]);
            NSNumber *rNum = ([pci[@"revision"] isKindOfClass:[NSNull class]] ? nil : pci[@"revision"]);

            BOOL match = vNum && dNum &&
                         ([vNum unsignedIntValue] == expectedVendor) &&
                         ([dNum unsignedIntValue] == expectedDevice);
            if (match && checkSubsys) {
                if (!svNum || !sdNum || [svNum unsignedIntValue] != subVen || [sdNum unsignedIntValue] != subDev) match = NO;
            }
            if (match && checkRev) {
                if (!rNum || [rNum unsignedIntValue] != expectedRev) match = NO;
            }
            if (explicitRegistryID != 0 && regID != explicitRegistryID) match = NO;

            if (match) [candidates addObject:d];

            [deviceReports addObject:@{
                @"name": d.name ?: @"unknown",
                @"registryID": @(regID),
                @"registryIDHex": JsonHex(regID),
                @"isLowPower": @(d.isLowPower),
                @"hasUnifiedMemory": @(d.hasUnifiedMemory),
                @"pciVendorId": vNum ? vNum : [NSNull null],
                @"pciDeviceId": dNum ? dNum : [NSNull null],
                @"subsystemVendorId": svNum ? svNum : [NSNull null],
                @"subsystemDeviceId": sdNum ? sdNum : [NSNull null],
                @"revision": rNum ? rNum : [NSNull null],
                @"ioChain": pci[@"ioRegistryPathClasses"],
                @"matchedTarget": @(match)
            }];
        }

        NSDictionary *at01 = @{
            @"expectedVendor": @(expectedVendor),
            @"expectedDevice": @(expectedDevice),
            @"expectedSubsysChecked": @(checkSubsys),
            @"expectedRevisionChecked": @(checkRev),
            @"explicitRegistryID": @(explicitRegistryID),
            @"totalMetalDevices": @(all.count),
            @"matchedTargetCount": @(candidates.count),
            @"pass": @(candidates.count == 1),
            @"devices": deviceReports
        };
        NSData *at01Json = [NSJSONSerialization dataWithJSONObject:at01 options:NSJSONWritingPrettyPrinted error:nil];
        [at01Json writeToFile:[outDir stringByAppendingPathComponent:@"metal_devices.json"] atomically:YES];

        printf("AT01 Metal devices: %lu, matched target (vendor=%#llx device=%#llx): %lu\n",
               (unsigned long)all.count, (unsigned long long)expectedVendor,
               (unsigned long long)expectedDevice, (unsigned long)candidates.count);
        for (NSDictionary *r in deviceReports) {
            printf("  %s regID=%s pci=%s:%s match=%s\n",
                   [r[@"name"] UTF8String], [r[@"registryIDHex"] UTF8String],
                   [[r[@"pciVendorId"] description] UTF8String],
                   [[r[@"pciDeviceId"] description] UTF8String],
                   [r[@"matchedTarget"] boolValue] ? "yes" : "no");
        }

        if (listOnly) {
            if (candidates.count != 1) {
                fprintf(stderr, "AT01 FAIL: expected exactly 1 target GPU, got %lu. Refusing to use another GPU.\n", (unsigned long)candidates.count);
                return 2;
            }
            printf("AT01 PASS (identity matched via IORegistry PCI identity; physical display output not tested).\n");
            return 0;
        }

        if (candidates.count != 1) {
            fprintf(stderr, "AT02 ABORT: target GPU not uniquely selected. Never using default GPU fallback.\n");
            return 2;
        }
        id<MTLDevice> device = candidates[0];
        printf("AT02 executing on device: %s (registryID=%s)\n", [device.name UTF8String],
               [JsonHex(device.registryID) UTF8String]);

        id<MTLLibrary> lib = [device newLibraryWithSource:kShaderSource options:nil error:nil];
        if (!lib) {
            fprintf(stderr, "Metal library compile failed.\n");
            return 3;
        }
        id<MTLFunction> vs = [lib newFunctionWithName:@"vs_main"];
        id<MTLFunction> fs = [lib newFunctionWithName:@"fs_main"];

        MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
        pd.vertexFunction = vs;
        pd.fragmentFunction = fs;
        pd.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        NSError *err = nil;
        id<MTLRenderPipelineState> pso = [device newRenderPipelineStateWithDescriptor:pd error:&err];
        if (!pso) {
            fprintf(stderr, "Render pipeline creation failed: %s\n", [[err localizedDescription] UTF8String]);
            return 3;
        }

        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                       width:kWidth
                                                                                      height:kHeight
                                                                                   mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        td.storageMode = MTLStorageModeManaged;

        const uint32_t seeds[2] = {0x13579BDFu, 0x2468ACE0u};
        NSMutableArray<NSDictionary *> *runs = [NSMutableArray array];
        BOOL allPass = YES;

        // Negative control first: deliberately wrong reference (inverted seed) MUST fail.
        NSMutableData *negExpected = [NSMutableData dataWithLength:kWidth * kHeight * 4];
        ExpectedBGRA(seeds[0] ^ 0xDEADBEEFu, negExpected.mutableBytes, negExpected.length);
        BOOL negativeControlDetected = NO;
        NSUInteger negMismatch = 0, negMaxDiff = 0;

        for (int g = 0; g < 2; g++) {
            id<MTLTexture> tex = [device newTextureWithDescriptor:td];
            if (!tex) {
                fprintf(stderr, "Failed to allocate offscreen texture.\n");
                return 3;
            }
            uint8_t *actualBuf = calloc(kWidth * kHeight, 4);
            uint8_t *refBuf = malloc(kWidth * kHeight * 4);
            ExpectedBGRA(seeds[g], refBuf, kWidth * kHeight * 4);

            for (int run = 0; run < 5; run++) {
                id<MTLCommandQueue> queue = [device newCommandQueue];
                id<MTLCommandBuffer> cmd = [queue commandBuffer];
                MTLRenderPassDescriptor *rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                rpd.colorAttachments[0].texture = tex;
                rpd.colorAttachments[0].loadAction = MTLLoadActionClear;
                rpd.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
                rpd.colorAttachments[0].storeAction = MTLStoreActionStore;

                id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
                [enc setRenderPipelineState:pso];
                PatternUniforms u = {seeds[g], (uint32_t)g, {0}};
                [enc setFragmentBytes:&u length:sizeof(u) atIndex:0];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [enc endEncoding];

                // Ensure Managed texture is coherent before CPU getBytes.
                id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
                [blit synchronizeResource:tex];
                [blit endEncoding];

                __block BOOL done = NO;
                __block NSUInteger gpuStatus = 0;
                dispatch_semaphore_t sem = dispatch_semaphore_create(0);
                [cmd addCompletedHandler:^(id<MTLCommandBuffer> cb) {
                    gpuStatus = (NSUInteger)cb.status;
                    done = YES;
                    dispatch_semaphore_signal(sem);
                }];
                uint64_t t0 = mach_absolute_time();
                [cmd commit];
                long timedOut = dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(kTimeoutSeconds * NSEC_PER_SEC)));
                uint64_t t1 = mach_absolute_time();
                if (timedOut != 0) {
                    fprintf(stderr, "GPU TIMEOUT on group=%d run=%d after %.1fs\n", g, run, kTimeoutSeconds);
                    free(actualBuf); free(refBuf);
                    return 3;
                }
                (void)t1; (void)t0;
                if (!done || gpuStatus != MTLCommandBufferStatusCompleted || cmd.error != nil) {
                    fprintf(stderr, "GPU command error on group=%d run=%d: %s\n", g, run,
                            [[cmd.error localizedDescription] UTF8String] ?: "status != Completed");
                    free(actualBuf); free(refBuf);
                    return 3;
                }

                [tex getBytes:actualBuf bytesPerRow:kWidth * 4
                    fromRegion:MTLRegionMake2D(0, 0, kWidth, kHeight) mipmapLevel:0];

                NSUInteger mm = 0, md = 0;
                NSDictionary *cmp = CompareImages(actualBuf, refBuf, tolerance, &mm, &md);
                if (g == 0 && run == 0) {
                    NSDictionary *negCmp = CompareImages(actualBuf, negExpected.mutableBytes, tolerance, &negMismatch, &negMaxDiff);
                    negativeControlDetected = ([negCmp[@"mismatchPixels"] unsignedIntegerValue] > 0);
                }

                NSString *actualPpm = [outDir stringByAppendingPathComponent:[NSString stringWithFormat:@"actual_group%d_run%d.ppm", g, run]];
                WritePPM(actualPpm, actualBuf, kWidth * kHeight * 4);
                if (run == 0) {
                    NSString *expPpm = [outDir stringByAppendingPathComponent:[NSString stringWithFormat:@"expected_group%d.ppm", g]];
                    WritePPM(expPpm, refBuf, kWidth * kHeight * 4);
                }

                BOOL runPass = ([cmp[@"mismatchPixels"] unsignedIntegerValue] == 0);
                if (!runPass) allPass = NO;
                [runs addObject:@{
                    @"group": @(g),
                    @"run": @(run),
                    @"seedHex": JsonHex(seeds[g]),
                    @"pass": @(runPass),
                    @"comparison": cmp,
                    @"commandStatus": @"completed",
                    @"actualImage": actualPpm
                }];
                printf("AT02 group=%d run=%d pass=%s mismatches=%s maxDiff=%s\n",
                       g, run, runPass ? "yes" : "no",
                       [[cmp[@"mismatchPixels"] description] UTF8String],
                       [[cmp[@"maxChannelDiff"] description] UTF8String]);
            }
            free(actualBuf);
            free(refBuf);
        }

        int exitCode = 0;
        if (!negativeControlDetected) {
            fprintf(stderr, "AT02 NEGATIVE CONTROL FAILED: detector did not reject wrong reference image!\n");
            exitCode = 5;
        } else if (!allPass) {
            exitCode = 4;
        }

        NSDictionary *summary = @{
            @"targetDevice": device.name ?: @"unknown",
            @"targetRegistryID": @(device.registryID),
            @"iterationsPerGroup": @5,
            @"groupCount": @2,
            @"totalRuns": @(runs.count),
            @"tolerancePerChannel": @(tolerance),
            @"negativeControlDetectedError": @(negativeControlDetected),
            @"negativeControlMismatchPixels": @(negMismatch),
            @"negativeControlMaxChannelDiff": @(negMaxDiff),
            @"allRenderRunsPassed": @(allPass),
            @"overallPass": @(exitCode == 0),
            @"runs": runs
        };
        NSData *summaryJson = [NSJSONSerialization dataWithJSONObject:summary options:NSJSONWritingPrettyPrinted error:nil];
        [summaryJson writeToFile:[outDir stringByAppendingPathComponent:@"at02_result.json"] atomically:YES];

        printf("AT02 %s (negativeControlDetected=%s, allRenderRunsPassed=%s). Artifacts in %s\n",
               exitCode == 0 ? "PASS" : "FAIL",
               negativeControlDetected ? "yes" : "no", allPass ? "yes" : "no", [outDir UTF8String]);
        return exitCode;
    }
}
