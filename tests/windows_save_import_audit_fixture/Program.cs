// SPDX-License-Identifier: GPL-3.0-only
using System.Buffers.Binary;
using System.Text;
using LibertyLink;
static void Check(bool value,string label){if(!value)throw new Exception(label);}
static void Reject(byte[] bytes,string label){
    try{WindowsSaveImportAudit.Inspect(new MemoryStream(bytes));throw new Exception("accepted "+label);}
    catch(IOException){}
}
static byte[] FakePe(){
    const int pe=0x80,op=pe+24,section=op+224;
    var b=new byte[0xc00];
    void W16(int o,ushort v)=>BinaryPrimitives.WriteUInt16LittleEndian(b.AsSpan(o),v);
    void W32(int o,uint v)=>BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(o),v);
    int At(uint rva)=>checked((int)(rva-0x1000+0x400));
    void R(uint rva,uint v)=>W32(At(rva),v);
    void S(uint rva,string s)=>Encoding.ASCII.GetBytes(s).CopyTo(b,At(rva));
    W16(0,0x5a4d);W32(60,pe);W32(pe,0x4550);W16(pe+4,0x14c);W16(pe+6,1);W16(pe+20,224);
    W16(op,0x10b);W32(op+92,16);W32(op+104,0x1000);W32(op+108,60);W32(op+200,0x1500);W32(op+204,32);
    W32(section+12,0x1000);W32(section+16,0x800);W32(section+20,0x400);
    R(0x1000,0x1100);R(0x100c,0x1080);R(0x1010,0x1140);
    R(0x1014,0x1120);R(0x1020,0x1090);R(0x1024,0x1160);
    S(0x1080,"SHELL32.dll");S(0x1090,"KERNEL32.dll");
    R(0x1100,0x1200);R(0x1104,0x1240);R(0x1108,0x80000007);
    R(0x1120,0x1280);R(0x1124,0x12c0);
    S(0x1202,"SHGetFolderPathW");S(0x1242,"SHGetSpecialFolderLocation");
    S(0x1282,"CreateFileW");S(0x12c2,"GetProcAddress");
    return b;
}
byte[] fixture=FakePe();
var result=WindowsSaveImportAudit.Inspect(new MemoryStream(fixture));
Check(result.KnownFolderCalls.SequenceEqual(new[]{"SHGetFolderPathW"}),"known-folder candidate");
Check(result.OtherFolderCalls&&result.DirectFileCalls&&result.DynamicResolution&&result.DelayImports&&result.OrdinalImports,"risk flags");
Check(result.Describe(false).Contains("not isolation certification"),"no false isolation claim");
Check(result.Describe(true).Contains("není certifikát izolace"),"localized warning");
Reject(fixture[..50],"truncated file");
byte[] invalid=(byte[])fixture.Clone();invalid[0]=0;Reject(invalid,"bad DOS");
invalid=(byte[])fixture.Clone();BinaryPrimitives.WriteUInt16LittleEndian(invalid.AsSpan(0x84),0x8664);Reject(invalid,"unsupported x64");
invalid=(byte[])fixture.Clone();BinaryPrimitives.WriteUInt32LittleEndian(invalid.AsSpan(0x80+24+104),0xfffffff0);Reject(invalid,"bad RVA");
invalid=(byte[])fixture.Clone();BinaryPrimitives.WriteUInt32LittleEndian(invalid.AsSpan(0x40c),0x17ff);invalid[0xbff]=65;Reject(invalid,"nonterminated import name");
invalid=(byte[])fixture.Clone();BinaryPrimitives.WriteUInt32LittleEndian(invalid.AsSpan(0x80+24+108),20);Reject(invalid,"unterminated descriptors");
// Direct shell imports with an OriginalFirstThunk remain candidates, but
// API-set aliases, other module names and nameless tables never do.
static void W32(byte[] b,int at,uint n)=>BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(at),n);
static byte[] OneShell(){
    var b=FakePe();
    Array.Clear(b,0x414,40); // first descriptor only + terminator
    W32(b,0x504,0); // one named import + terminator
    W32(b,0x80+24+200,0);W32(b,0x80+24+204,0);
    return b;
}
static void Module(byte[] b,string name){
    W32(b,0x40c,0x1300);
    Encoding.ASCII.GetBytes(name).CopyTo(b,0x700);
}
var directShell=OneShell();
var directResult=WindowsSaveImportAudit.Inspect(new MemoryStream(directShell));
Check(directResult.KnownFolderCalls.SequenceEqual(new[]{"SHGetFolderPathW"})&&!directResult.OtherFolderCalls&&!directResult.MissingNamedThunks,"bounded named shell candidate");
foreach(var module in new[]{"api-ms-win-shell-shellfolders-l1-1-0.dll","ext-ms-win-shell-shell32-l1-2-0.dll","unrelated.dll"}){
    var alias=OneShell();Module(alias,module);
    var a=WindowsSaveImportAudit.Inspect(new MemoryStream(alias));
    Check(a.KnownFolderCalls.Length==0&&a.OtherFolderCalls,"unpatchable named folder module rejected: "+module);
}
var absent=OneShell();W32(absent,0x400,0);W32(absent,0x540,0x1200);
var missing=WindowsSaveImportAudit.Inspect(new MemoryStream(absent));
Check(missing.MissingNamedThunks&&missing.OtherFolderCalls&&missing.KnownFolderCalls.Length==0,"FirstThunk fallback not counted as patchable");
Check(missing.Describe(false).Contains("missing named import table"),"exact missing-thunk risk displayed");
var mixed=FakePe();W32(mixed,0x420,0x1300);Encoding.ASCII.GetBytes("api-ms-win-shell-shellfolders-l1-1-0.dll").CopyTo(mixed,0x700);
W32(mixed,0x520,0x1200);W32(mixed,0x524,0);
var m=WindowsSaveImportAudit.Inspect(new MemoryStream(mixed));
Check(m.KnownFolderCalls.SequenceEqual(new[]{"SHGetFolderPathW"})&&m.OtherFolderCalls,"mixed direct and alias explicitly incomplete");
Check(result.Describe(false).Contains("delay imports")&&result.Describe(false).Contains("direct file APIs")&&result.Describe(false).Contains("dynamic path/API resolution"),"specific coverage flags displayed");
Console.WriteLine("PASS: synthetic PE32 direct named candidates, mixed/alias/OFT and bypass risk flags, bounded malformed-table rejection");
