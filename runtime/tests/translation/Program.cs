// SPDX-License-Identifier: GPL-3.0-only
using System.Buffers.Binary;
using Translator.Core.Build;
using Translator.Core.Loading;
using Translator.Core.Mods;
using Translator.Core.Translation;

// Synthetic guest code only. r3 = write pipe, r4 = vertex input (draw)
// or the BP failure flag (flush). Each function occupies one 256-byte slot.
const uint Draw = 0x80001000, Vertices = Draw + 0x100, Flush = Draw + 0x200;
const uint Startup = Draw + 0x300, TimeBase = Draw + 0x400, Quantize = Draw + 0x500;
const uint Stack = Draw + 0x600, Interleaved = Draw + 0x700;
const uint Words = Draw + 0x800;
const uint SaveFprs = Draw + 0x900, RestoreFprs = Draw + 0xA00;
var code = new byte[0xB00];
void Emit(uint address, params uint[] words)
{
    if (words.Length > 64) throw new InvalidDataException("Guest slot overflow");
    foreach (uint word in words)
    {
        BinaryPrimitives.WriteUInt32BigEndian(code.AsSpan((int)(address - Draw)), word);
        address += 4;
    }
}

Emit(Draw,
    0x3CA00C00, 0x60A58000, 0x7CB9E3A6, // lis/ori r5,0x0C008000; mtspr 921,r5
    0x3CC0CC00, 0x38E00020,             // lis r6,0xCC00; li r7,32
    0xB0E60024, 0x90E63010,             // sth CP end; stw PI end
    0x38E00011, 0xB0E60002,             // enable linked CP reader
    0x3D008000,                         // lis r8,0x8000
    0x3CE00850, 0x90E80080,             // store the display list through cached MEM1
    0x3CE02200, 0x60E70870, 0x90E80084,
    0x3CE00001, 0x60E76008, 0x90E80088,
    0x38E00040, 0x98E30000,             // call list at physical 128, size 32
    0x38E00080, 0x90E30000,
    0x38E00020, 0x90E30000,
    0x38E00090, 0x98E30000,             // triangles, three vertices
    0x38E00003, 0xB0E30000,
    0x7C0802A6, 0x90010004,             // mflr r0; stw r0,4(r1)
    0x48000089,                         // bl Vertices (from Draw + 0x78)
    0x80010004, 0x7C0803A6,             // lwz r0,4(r1); mtlr r0
    0x3CC0CC00, 0xA0660002,             // lhz r3,2(r6) reads back CP control
    0x38630007, 0x90610008,             // addi r3,r3,7; stw r3,8(r1)
    0x4E800020);                        // blr

Emit(Vertices,
    0x80E40018,                         // lwz r7,24(r4) loads RGBA8
    0xC0240000, 0xD0230000, 0xC0240004, 0xD0230000, 0x90E30000, // lfs/stfs x,y; stw RGBA8
    0xC0240008, 0xD0230000, 0xC024000C, 0xD0230000, 0x90E30000,
    0xC0240010, 0xD0230000, 0xC0240014, 0xD0230000, 0x90E30000,
    0x4E800020);

Emit(Flush,
    0x2C040000, 0x41820008, 0x3C806152, // cmpwi r4,0; beq +8; lis r4,0x6152
    0x90830000, 0x38A00000,             // stw r4,0(r3); li r5,0
    0x90A30000, 0x90A30000, 0x90A30000, // complete the second burst
    0x4E800020);

Emit(Startup,
    0xFDFE0D8E, 0xFFA0004C, 0xFC40048E, // mtfsf 255,f1; mtfsb1 29; mffs f2
    0x7C99FBA6,                         // mtspr 1017,r4
    0x7CB9FAA6, 0x70A60001, 0x4082FFF8, // mfspr r5,1017; andi. r6,r5,1; bne -8
    0x7CA01F2C,                         // sthbrx r5,0,r3
    0x44000002, 0x4E800020);            // sc; blr

Emit(TimeBase,
    0x7C6D42E6, 0x7C8C42E6, 0x7CAD42E6, // mftbu r3; mftb r4; mftbu r5
    0x7C032800, 0x4082FFF0, 0x4E800020); // cmpw r3,r5; bne -16; blr

Emit(Quantize,
    0xE0231000, 0xF0231008,             // psq_l/st f1,0/8(r3),0,1
    0xE041A000, 0xF041A008,             // psq_l/st f2,0/8(r1),1,2
    0x4E800020);

Emit(Stack,
    0x93010000, 0x93210004, 0x93410008, 0x9361000C, // save r24..27
    0x93810010, 0x93A10014, 0x93C10018, 0x93E1001C, // save r28..31
    0x83010020, 0x83210024, 0x83410028, 0x8361002C, // restore from a separate slot
    0x83810030, 0x83A10034, 0x83C10038, 0x83E1003C,
    0x7F83E378, 0x4E800020);                       // mr r3,r28; blr

// Even a single intervening stw through r5 may submit FIFO work.
Emit(Interleaved,
    0x90640000, 0x90640004, 0x90640008, 0x9064000C,
    0x90650000,
    0x90640010, 0x90640014, 0x90640018, 0x9064001C,
    0x4E800020);

Emit(Words,
    0x80C30000, 0x80E30004, 0x81030008, 0x8123000C, // lwz r6..9 from r3
    0x90C40000, 0x90E40004, 0x91040008, 0x9124000C, // stw r6..9 to r4
    0x4E800020);

// Scalar f28..31, each saved as a double and a duplicated GQR0 single pair.
Emit(SaveFprs,
    0xDBE10030, 0xF3E10038, 0xDBC10020, 0xF3C10028,
    0xDBA10010, 0xF3A10018, 0xDB810000, 0xF3810008,
    0x4E800020);
Emit(RestoreFprs,
    0xCBE10070, 0xCBC10060, 0xCBA10050, 0xCB810040,
    0xCB610030, 0xCB410020, 0xCB210010, 0xCB010000,
    0xD8040000 | (31u << 21), 0xD8040008 | (30u << 21), // stfd f31/f30 to r4
    0x4E800020);

var root = Directory.CreateDirectory(args.Single()).FullName;
var functions = Directory.CreateDirectory(Path.Combine(root, "functions")).FullName;
var native = Directory.CreateDirectory(Path.Combine(root, "native")).FullName;
var range = AddressRange.FromStartAndSize(Draw, (uint)code.Length);
var image = new ProgramImage(code, range, range, default, ChecksumUtilities.Sha256Hex(code), Draw);
var translator = new FunctionTranslator(image);
var entries = new HashSet<uint> { Draw, Vertices, Flush, Startup, TimeBase, Quantize, Stack, Interleaved, Words, SaveFprs, RestoreFprs };
var options = new TranslationOptions(KnownFunctionEntryPoints: entries, EnableLeafInlining: false);
var metadata = new List<BaseTranslationFunctionMetadata>();
int unsupported = 0;
foreach (uint entry in entries)
{
    // A call-free leaf with a known GQR entry uses the upstream short-range threshold.
    var result = translator.Translate(entry, entry switch
    {
        Words => options with { GqrEntryConstants = new Dictionary<string, uint> { ["gqr0"] = 0 } },
        SaveFprs => options with { GqrInvariants = new Dictionary<string, uint> { ["gqr0"] = 0 } },
        _ => options
    });
    if (entry == SaveFprs && (!result.CxxCode.Contains("PpcSaveStackFprsInline(") ||
                              !result.CxxCode.Contains("- 8u, 64u)")))
        throw new InvalidDataException("Expected one complete interleaved FPR save");
    if (entry == RestoreFprs && result.CxxCode.Split("PpcRestoreStackFprsInline(").Length != 5)
        throw new InvalidDataException("Expected four FPR restore pairs");
    if (entry == Words && (result.CxxCode.Split("ResolveRangeHost").Length != 3 ||
                           result.CxxCode.Split("ReadResolvedPair32").Length != 3 ||
                           result.CxxCode.Split("WriteResolvedPair32").Length != 3))
        throw new InvalidDataException("Expected one resolution and two pairs per four words");
    if (entry == Stack && (!result.CxxCode.Contains("WriteStackGprs<8>") ||
                           !result.CxxCode.Contains("ReadStackGprs<8>") ||
                           result.CxxCode.Split("ResolveStackRangeHost").Length != 3))
        throw new InvalidDataException("Expected one stack resolution for each eight-register group");
    if (entry == Interleaved && (result.CxxCode.Contains("ResolveRangeHost") ||
                                 !result.CxxCode.Contains("WriteResolvedPair32")))
        throw new InvalidDataException("RAM pointer survived a potential FIFO write");
    unsupported += result.Metrics.UnsupportedInstructionCount;
    var path = Path.Combine(functions, $"{entry:X8}.cpp");
    File.WriteAllText(path, result.CxxCode);
    metadata.Add(BaseTranslationFunctionMetadata.FromTranslation(functions, path, result));
}

// Translate validates SSA before returning. Let the upstream emitter check
// translation quality and produce both registration tables and their manifest.
var manifest = Path.Combine(root, "metadata.json");
BaseTranslationOutputMetadataFile.WriteIfChangedAtomic(manifest,
    BaseTranslationOutputMetadata.Create(metadata, new TranslationQualityMetadata(unsupported, 0)));
TranslatedBuildShardEmitter.Emit(new TranslatedBuildShardOptions(
    manifest, functions, Path.Combine(root, "shards"), native,
    BaseShardCount: 1, RegistrationShardCount: 1));
