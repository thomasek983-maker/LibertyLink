// SPDX-License-Identifier: GPL-3.0-only
using System.Buffers.Binary;
using System.Text;
namespace LibertyLink;

// Read-only PE32 import assessment. Nothing here installs hooks, proves
// startup order, changes the EXE, or enables guest launch. The output contains
// only allowlisted Win32 API names and capability flags, never binary contents.
internal sealed record WindowsSaveImportAssessment(string[] KnownFolderCalls, bool OtherFolderCalls,
    bool DirectFileCalls,bool DynamicResolution,bool DelayImports,bool OrdinalImports,bool MissingNamedThunks)
{
    internal string Describe(bool cz){
        string known=KnownFolderCalls.Length==0?(cz?"nenalezen":"not found"):string.Join(", ",KnownFolderCalls);
        var risks=new List<string>();
        if(OtherFolderCalls)risks.Add(cz?"nepodporované volání nebo alias složky":"unsupported folder call or alias");
        if(DirectFileCalls)risks.Add(cz?"přímé souborové API":"direct file APIs");
        if(DynamicResolution)risks.Add(cz?"dynamické vyhledávání cest/API":"dynamic path/API resolution");
        if(DelayImports)risks.Add(cz?"odložené importy":"delay imports");
        if(OrdinalImports)risks.Add(cz?"importy číslem":"ordinal imports");
        if(MissingNamedThunks)risks.Add(cz?"chybějící tabulka názvů importů":"missing named import table");
        return (cz?"Statický audit známých složek: ":"Static known-folder import audit: ")+known+
            (cz?"\nDalší cesty mimo kandidátní hook: ":"\nPotential paths outside a candidate hook: ")+
            (risks.Count>0?string.Join(", ",risks):(cz?"nezjištěny statickým auditem":"none observed statically"))+
            (cz?"\nAudit není certifikát izolace; běžné JOIN se nezměnilo.":"\nThis audit is not isolation certification; ordinary JOIN remains unchanged.");
    }
}
internal static class WindowsSaveImportAudit
{
    private static readonly HashSet<string> Known=new(StringComparer.Ordinal){
        "SHGetFolderPathA","SHGetFolderPathW","SHGetSpecialFolderPathA","SHGetSpecialFolderPathW","SHGetKnownFolderPath"};
    private static readonly HashSet<string> Other=new(StringComparer.Ordinal){
        "SHGetFolderLocation","SHGetSpecialFolderLocation","SHGetKnownFolderIDList","SHGetKnownFolderItem","SHGetPathFromIDListA",
        "SHGetPathFromIDListW","SHGetPathFromIDListEx","SHGetFolderPathEx","SHGetFolderPathAndSubDirA","SHGetFolderPathAndSubDirW",
        "GetUserProfileDirectoryA","GetUserProfileDirectoryW","GetProfilesDirectoryA","GetProfilesDirectoryW","SHGetSpecialFolderPath"};
    private static readonly HashSet<string> Direct=new(StringComparer.Ordinal){
        "CreateFileA","CreateFileW","CreateFile2","NtCreateFile","NtOpenFile","OpenFile","fopen","_wfopen",
        "FindFirstFileA","FindFirstFileW","FindFirstFileExA","FindFirstFileExW","GetFileAttributesA","GetFileAttributesW",
        "DeleteFileA","DeleteFileW","MoveFileExA","MoveFileExW","ReplaceFileA","ReplaceFileW","CreateDirectoryA","CreateDirectoryW",
        "NtSetInformationFile","ReadFile","WriteFile","SetFileInformationByHandle","GetFinalPathNameByHandleA","GetFinalPathNameByHandleW",
        "CopyFileA","CopyFileW","CopyFileExA","CopyFileExW","MoveFileA","MoveFileW","fopen_s","_wfopen_s","_open","_wopen","_fsopen","_wfsopen"};
    private static readonly HashSet<string> Dynamic=new(StringComparer.Ordinal){
        "GetProcAddress","LdrGetProcedureAddress","LoadLibraryA","LoadLibraryW","LoadLibraryExA","LoadLibraryExW",
        "LdrLoadDll","GetEnvironmentVariableA","GetEnvironmentVariableW","RegQueryValueExA","RegQueryValueExW",
        "GetEnvironmentStringsA","GetEnvironmentStringsW","ExpandEnvironmentStringsA","ExpandEnvironmentStringsW","GetCurrentDirectoryA","GetCurrentDirectoryW","GetModuleHandleA","GetModuleHandleW"};
    private record Section(uint Rva,uint RawSize,uint FileOffset);
    private static IOException Invalid()=>new("Unsupported or malformed PE32 import table.");
    private static byte[] Read(Stream file,long offset,int count){
        if(offset<0||count<0||offset>file.Length-count)throw Invalid();
        file.Position=offset;var bytes=new byte[count];file.ReadExactly(bytes);return bytes;
    }
    private static uint U32(byte[] value,int offset)=>BinaryPrimitives.ReadUInt32LittleEndian(value.AsSpan(offset));
    private static ushort U16(byte[] value,int offset)=>BinaryPrimitives.ReadUInt16LittleEndian(value.AsSpan(offset));
    internal static WindowsSaveImportAssessment InspectFile(string file){
        using var stream=new FileStream(file,FileMode.Open,FileAccess.Read,FileShare.Read);
        return Inspect(stream);
    }
    internal static WindowsSaveImportAssessment Inspect(Stream file)
    {
        if(!file.CanRead||!file.CanSeek||file.Length<64)throw Invalid();
        var dos=Read(file,0,64);
        if(U16(dos,0)!=0x5a4d)throw Invalid();
        uint pe=U32(dos,60);if(pe<64||pe>1024*1024)throw Invalid();
        byte[] coff=Read(file,pe,24);
        if(U32(coff,0)!=0x4550||U16(coff,4)!=0x14c)throw Invalid();
        int sectionCount=U16(coff,6), optionalSize=U16(coff,20);
        if(sectionCount<1||sectionCount>96||optionalSize<224||optionalSize>1024)throw Invalid();
        byte[] op=Read(file,(long)pe+24,optionalSize);
        if(U16(op,0)!=0x10b||U32(op,92)<14)throw Invalid();
        uint importRva=U32(op,104),importSize=U32(op,108);
        bool hasDelay=U32(op,200)!=0||U32(op,204)!=0;
        var sections=new List<Section>();
        for(int i=0;i<sectionCount;i++){
            byte[] sh=Read(file,(long)pe+24+optionalSize+i*40,40);
            uint rawSize=U32(sh,16),rawOffset=U32(sh,20);
            if((long)rawOffset+rawSize>file.Length)throw Invalid();
            sections.Add(new Section(U32(sh,12),rawSize,rawOffset));
        }
        long Offset(uint rva,int size){
            var matching=sections.Where(s=>rva>=s.Rva&&(ulong)rva+ (uint)size<=(ulong)s.Rva+s.RawSize).ToArray();
            if(matching.Length!=1)throw Invalid();
            return (long)matching[0].FileOffset+rva-matching[0].Rva;
        }
        uint Add(uint rva,uint delta){if((ulong)rva+delta>uint.MaxValue)throw Invalid();return rva+delta;}
        string Ascii(uint rva){
            long offset=Offset(rva,1);
            var section=sections.Single(s=>rva>=s.Rva&&(ulong)rva+1<=(ulong)s.Rva+s.RawSize);
            int length=(int)Math.Min(256u,section.RawSize-(rva-section.Rva));
            byte[] data=Read(file,offset,length);
            int end=Array.IndexOf(data,(byte)0);
            if(end<=0||data.Take(end).Any(c=>c<33||c>126))throw Invalid();
            return Encoding.ASCII.GetString(data,0,end);
        }
        if(importRva==0&&importSize==0)return new([],false,false,false,hasDelay,false,false);
        if(importRva==0||importSize<20||importSize>1024*1024)throw Invalid();
        var found=new SortedSet<string>(StringComparer.Ordinal);
        bool other=false,direct=false,dynamic=false,ordinal=false,missing=false,terminated=false;
        int totalThunks=0;
        for(uint i=0;i<Math.Min(512u,importSize/20);i++){
            byte[] descriptor=Read(file,Offset(Add(importRva,i*20),20),20);
            if(descriptor.All(x=>x==0)){terminated=true;break;}
            uint names=U32(descriptor,0),nameRva=U32(descriptor,12),firstThunk=U32(descriptor,16);
            if(nameRva==0||firstThunk==0)throw Invalid();
            string module=Ascii(nameRva).ToLowerInvariant();
            // The test IAT implementation patches only direct named imports
            // from shell32/shfolder, not API-set aliases or bound thunks.
            bool shell=module=="shell32.dll"||module=="shfolder.dll";
            if(module.StartsWith("api-ms-win-shell-",StringComparison.Ordinal)||module.StartsWith("ext-ms-win-shell-",StringComparison.Ordinal))other=true;
            if(names==0){missing=true;other=true;continue;}
            bool thunkEnd=false;
            for(uint j=0;j<4096;j++){
                if(++totalThunks>32768)throw Invalid();
                uint name=U32(Read(file,Offset(Add(names,j*4),4),4),0);
                if(name==0){thunkEnd=true;break;}
                if((name&0x80000000)!=0){ordinal=true;continue;}
                // Hint is two bytes, followed by a bounded printable ASCII name.
                _=Read(file,Offset(name,2),2);
                string api=Ascii(Add(name,2));
                if(Known.Contains(api)){if(shell)found.Add(api);else other=true;}
                if(Other.Contains(api))other=true;
                if(Direct.Contains(api))direct=true;
                if(Dynamic.Contains(api))dynamic=true;
            }
            if(!thunkEnd)throw Invalid();
        }
        if(!terminated)throw Invalid();
        return new(found.ToArray(),other,direct,dynamic,hasDelay,ordinal,missing);
    }
}
