// SPDX-License-Identifier: GPL-3.0-only
using System.Globalization;
using Microsoft.VisualBasic.FileIO;
using LibertyLink;

// Locally reviewed evidence, not a certificate. CSV export can omit events or
// be edited; no code reading this report may activate Community.
internal static class TraceReview
{
    internal const int MaxBytes=32*1024*1024,MaxRows=200_000;
    internal sealed record Result(int Rows,int Starts,int Exits,int OwnSaveReads,int OwnSaveWrites,
        int ProtectedPathAccesses,int OtherSavePathAccesses,int UnresolvedFilePaths,
        int AmbiguousPathEffects,int ChronologyIssues,int UnresolvedIoLengths,bool LooksConsistent);

    internal static bool Within(string root,string path)=>
        root.Equals(path,StringComparison.OrdinalIgnoreCase)||path.StartsWith(root.EndsWith('\\')?root:root+"\\",StringComparison.OrdinalIgnoreCase);

    static bool TryTime(string time,out TimeSpan parsed){
        string[] formats={"HH:mm:ss.FFFFFFF","H:mm:ss.FFFFFFF","h:mm:ss.FFFFFFF tt","hh:mm:ss.FFFFFFF tt","HH:mm:ss","H:mm:ss","h:mm:ss tt","hh:mm:ss tt"};
        if(DateTime.TryParseExact(time,formats,CultureInfo.InvariantCulture,DateTimeStyles.None,out var date)){
            parsed=date.TimeOfDay;return true;
        }
        parsed=default;return false;
    }
    static TimeSpan Elapsed(TimeSpan start,TimeSpan end){
        TimeSpan duration=end-start;
        return duration<TimeSpan.Zero?duration+TimeSpan.FromDays(1):duration;
    }
    static bool Near(TimeSpan time,TimeSpan observed){
        double delta=Math.Abs((time-observed).TotalSeconds);
        return Math.Min(delta,86400-delta)<=5;
    }
    static string Leaf(string path)=>path[(path.LastIndexOf('\\')+1)..];
    static bool IsSaveLike(string path)=>Leaf(path).StartsWith("SGTA4",StringComparison.OrdinalIgnoreCase);
    static bool IsPotentialSavePath(string path)
    {
        // SGTA4 slots and their backup/temp spellings are suspicious even
        // outside either Rockstar naming convention, including unexpected
        // installation or portable-save paths.
        if(IsSaveLike(path))return true;
        string[] parts=path.Split('\\');
        return parts.Any(x=>x.Equals("savegames",StringComparison.OrdinalIgnoreCase)||x.Equals("Profiles",StringComparison.OrdinalIgnoreCase))&&
            parts.Any(x=>WindowsCommunityProfile.KnownGameFolderNames.Contains(x,StringComparer.OrdinalIgnoreCase))&&
            parts.Any(x=>x.Equals("Rockstar Games",StringComparison.OrdinalIgnoreCase));
    }
    static string? ExpectedSaveRoot(string path,params string[] roots)
    {
        foreach(string root in roots)
            foreach(string game in WindowsCommunityProfile.KnownGameFolderNames)
                foreach(string leaf in new[]{"Profiles","savegames"}){
                    string candidate=root+"\\Rockstar Games\\"+game+"\\"+leaf;
                    if(Within(candidate,path))return candidate;
                }
        return null;
    }
    static bool IsGtaSaveSlot(string path)
    {
        string leaf=Leaf(path);
        return leaf.Length==7&&leaf.StartsWith("SGTA4",StringComparison.OrdinalIgnoreCase)&&
            char.IsAsciiDigit(leaf[5])&&char.IsAsciiDigit(leaf[6]);
    }
    // A SUCCESS row with zero bytes is not positive evidence of a save
    // write. Only count an explicit decimal transfer Length from the English
    // Procmon Detail field; unrecognized/duplicate lengths stay inconclusive.
    static bool TryTransferLength(string detail,out ulong length){
        length=0;bool seen=false;
        foreach(var part in detail.Split(", ",StringSplitOptions.None)){
            if(!part.StartsWith("Length:",StringComparison.Ordinal))continue;
            if(seen)return false;
            seen=true;
            string digits=part[7..].Trim();
            if(digits.Length==0)return false;
            string[] groups=digits.Split(',');
            if(groups.Any(g=>g.Length==0||!g.All(char.IsAsciiDigit))||
                groups.Length>1&&(groups[0].Length>3||groups.Skip(1).Any(g=>g.Length!=3))||
                !ulong.TryParse(digits,NumberStyles.AllowThousands,CultureInfo.InvariantCulture,out length))return false;
        }
        return seen;
    }
    static bool IsFileOperation(string op)=>op is "CreateFile" or "ReadFile" or "WriteFile" or "QueryOpen" or "CloseFile" or "Cleanup" or
        "QueryDirectory" or "NotifyChangeDirectory" or "CreateFileMapping" or "FlushBuffersFile" or
        "LockFile" or "UnlockFileSingle" or "FileSystemControl" or "DirectoryControl"||
        op.StartsWith("Set",StringComparison.Ordinal)||op.StartsWith("Query",StringComparison.Ordinal)&&op.EndsWith("File",StringComparison.Ordinal);
    static bool AmbiguousDestination(string op,string detail)
    {
        // Procmon's Path may describe the source, not the destination. This
        // narrow automated review does not attempt to interpret localized or
        // truncated Detail strings as a verified destination. The original
        // full trace needs manual review even for a legitimate owned rename.
        if(op.StartsWith("Rename",StringComparison.OrdinalIgnoreCase)||op.StartsWith("Move",StringComparison.OrdinalIgnoreCase)||
            (op.StartsWith("Set",StringComparison.OrdinalIgnoreCase)||op.StartsWith("Create",StringComparison.OrdinalIgnoreCase)||
             op.StartsWith("Delete",StringComparison.OrdinalIgnoreCase))&&
            (op.Contains("Rename",StringComparison.OrdinalIgnoreCase)||op.Contains("Link",StringComparison.OrdinalIgnoreCase)||
             op.Contains("Reparse",StringComparison.OrdinalIgnoreCase)||op is "SetInformationFile" or "SetFileInformation"))return true;
        if(op=="FileSystemControl")
            return !detail.Trim().Equals("Control: FSCTL_GET_REPARSE_POINT",StringComparison.OrdinalIgnoreCase);
        if(detail.Contains("FileRenameInformation",StringComparison.OrdinalIgnoreCase)||
            detail.Contains("FileLinkInformation",StringComparison.OrdinalIgnoreCase)||
            detail.Contains("FSCTL_SET_REPARSE_POINT",StringComparison.OrdinalIgnoreCase)||
            detail.Contains("FSCTL_DELETE_REPARSE_POINT",StringComparison.OrdinalIgnoreCase))return true;
        return false;
    }

    internal static Result Read(TextReader input,uint pid,TimeSpan created,TimeSpan exited,string docs,string local,string roaming,string story)
    {
        using var csv=new TextFieldParser(input){HasFieldsEnclosedInQuotes=true,TrimWhiteSpace=false};
        csv.SetDelimiters(",");
        string[] header=csv.ReadFields()??throw new IOException("Missing trace header");
        string[] required={"Time of Day","Process Name","PID","Operation","Path","Result","Detail"};
        if(header.Length>16||header.Distinct(StringComparer.Ordinal).Count()!=header.Length||
            required.Any(f=>!header.Contains(f,StringComparer.Ordinal)))throw new IOException("Unrecognized Process Monitor CSV");
        int idx(string value)=>Array.IndexOf(header,value);
        int time=idx(required[0]),name=idx(required[1]),id=idx(required[2]),operation=idx(required[3]),path=idx(required[4]),outcome=idx(required[5]),detail=idx(required[6]);
        if(created<TimeSpan.Zero||created>=TimeSpan.FromDays(1)||exited<TimeSpan.Zero||exited>=TimeSpan.FromDays(1))
            throw new IOException("Invalid observed process time");
        var observedDuration=Elapsed(created,exited);
        if(observedDuration<=TimeSpan.Zero||observedDuration>TimeSpan.FromMinutes(30))
            throw new IOException("Observed process interval is not a bounded baseline");
        int rows=0,starts=0,exits=0,reads=0,writes=0,protectedPaths=0,other=0,unresolved=0,ambiguous=0,chronology=0,unresolvedIo=0;
        bool active=false,ordered=true,timeMatch=true;
        TimeSpan? traceStart=null;
        TimeSpan previous=TimeSpan.Zero;
        while(!csv.EndOfData)
        {
            string[] fields=csv.ReadFields()??throw new IOException("Malformed trace");
            if(++rows>MaxRows||fields.Length!=header.Length||fields.Any(f=>f.Length>32760))
                throw new IOException("Trace bounds exceeded");
            if(!fields[name].Equals("GTAIV.exe",StringComparison.OrdinalIgnoreCase)||!uint.TryParse(fields[id],NumberStyles.None,CultureInfo.InvariantCulture,out uint rowPid)||rowPid!=pid)
                throw new IOException("Export must contain only the observed GTA process");
            string op=fields[operation];
            bool parsed=TryTime(fields[time],out var at);
            if(!parsed)chronology++;
            if(op=="Process Start"){
                starts++;ordered&=!active&&exits==0;active=true;
                timeMatch&=parsed&&Near(at,created);
                if(starts==1&&parsed)traceStart=at;
                continue;
            }
            if(parsed&&traceStart is TimeSpan began){
                var elapsed=Elapsed(began,at);
                if(elapsed<previous||elapsed>observedDuration+TimeSpan.FromSeconds(10))chronology++;
                if(elapsed>previous)previous=elapsed;
            }else if(parsed)chronology++;
            if(op=="Process Exit"){exits++;ordered&=active;active=false;timeMatch&=parsed&&Near(at,exited);continue;}
            if(!active)ordered=false;
            if(AmbiguousDestination(op,fields[detail]))ambiguous++;
            string? canonical=WindowsCommunityProfile.CanonicalDrivePath(fields[path]);
            if(canonical is null){
                if(IsFileOperation(op)||IsSaveLike(fields[path]))unresolved++;
                continue;
            }
            // Even file operation names not recognized by this narrow CSV
            // parser cannot hide an explicit access to the protected root
            // or an unexpected save-like path.
            if(Within(story,canonical)){protectedPaths++;continue;}
            if(!IsPotentialSavePath(canonical))continue;
            string? ownRoot=ExpectedSaveRoot(canonical,docs,local,roaming);
            if(ownRoot is null){other++;continue;}
            if(IsGtaSaveSlot(canonical)){
                // A slot directly in Profiles/savegames does not prove the
                // expected per-profile path; require at least one component.
                if(canonical.Length<=ownRoot.Length+1||!canonical[(ownRoot.Length+1)..].Contains('\\')){
                    other++;continue;
                }
                if(fields[outcome]=="SUCCESS"&&op is "ReadFile" or "WriteFile"){
                    if(!TryTransferLength(fields[detail],out ulong bytes)){unresolvedIo++;continue;}
                    if(bytes>0){if(op=="ReadFile")reads++;else writes++;}
                }
            }
        }
        bool consistent=rows>0&&starts==1&&exits==1&&ordered&&timeMatch&&!active&&writes>0&&
            protectedPaths==0&&other==0&&unresolved==0&&ambiguous==0&&chronology==0&&unresolvedIo==0;
        return new(rows,starts,exits,reads,writes,protectedPaths,other,unresolved,ambiguous,chronology,unresolvedIo,consistent);
    }

    internal static int SelfTest(){
        const string docs=@"C:\Users\Disposable\Documents",local=@"C:\Users\Disposable\AppData\Local",
            roaming=@"C:\Users\Disposable\AppData\Roaming",story=@"C:\Users\Story";
        const string head="Time of Day,Process Name,PID,Operation,Path,Result,Detail\n";
        string Row(string time,string op,string path,string result="SUCCESS",int pid=42,string? detail=null){
            detail??=op is "ReadFile" or "WriteFile"?"Offset: 0, Length: 4,096":"";
            return $"{time},GTAIV.exe,{pid},{op},\"{path}\",{result},\"{detail}\"\n";
        }
        string start=Row("10:00:00.0000000","Process Start",""),end=Row("10:00:10.0000000","Process Exit","");
        string save=docs+@"\Rockstar Games\GTA IV\Profiles\abc\SGTA400";
        string write=Row("10:00:05.0000000","WriteFile",save);
        Result Check(string body)=>Read(new StringReader(head+body),42,TimeSpan.FromHours(10),TimeSpan.FromHours(10)+TimeSpan.FromSeconds(10),docs,local,roaming,story);
        if(!Check(start+write+end).LooksConsistent||Check(start+end).LooksConsistent||
            Check(start+Row("10:00:05.0000000","WriteFile",docs+@"\Rockstar Games\GTA IV\Profiles\abc\settings.dat")+end).LooksConsistent||
            Check(start+write+Row("10:00:06.0000000","CreateFile",story+@"\a","ACCESS DENIED")+end).LooksConsistent||
            Check(start+write+Row("10:00:05.0000000","ReadFile",@"D:\Rockstar Games\GTA IV\savegames\SGTA4")+end).LooksConsistent||
            Check(start+write+Row("10:00:05.0000000","CreateFile",@"\Device\HarddiskVolume2\x")+end).LooksConsistent||
            Check(write+end).LooksConsistent||Check(start+write+end+end).LooksConsistent||
            Check(start+write+Row("09:00:05.0000000","Process Exit","")).LooksConsistent||
            Within(story,story+"Backup\\a"))throw new InvalidOperationException("Review policy failure");
        try{Check(start+Row("10:00:01.0000000","WriteFile",save,pid:44)+end);throw new InvalidOperationException("Foreign PID accepted");}
        catch(IOException){}
        if(!Check(start+Row("10:00:05","WriteFile",docs+@"\Rockstar Games\GTAIV\Profiles\abc\SGTA400")+end).LooksConsistent)
            throw new InvalidOperationException("Alternate exact save root refused");
        var midnight=Read(new StringReader(head+Row("23:59:58","Process Start","")+
            Row("00:00:01","WriteFile",save)+Row("00:00:05","Process Exit","")),42,
            new TimeSpan(23,59,58),new TimeSpan(0,0,5),docs,local,roaming,story);
        if(!midnight.LooksConsistent)throw new InvalidOperationException("Midnight trace refused");
        try{
            Read(new StringReader(head.Replace(",Detail","")+start+write+end),42,
                TimeSpan.FromHours(10),TimeSpan.FromHours(10)+TimeSpan.FromSeconds(10),docs,local,roaming,story);
            throw new InvalidOperationException("Missing trace detail accepted");
        }catch(IOException){}
        // Write real, disposable CSV files; the contents are entirely synthetic.
        // These regressions used to return LooksConsistent on the exact base.
        string temp=Directory.CreateTempSubdirectory("ll-trace-regression-").FullName;
        try{
            string sample=Path.Combine(temp,"trace.csv");
            var badCases=new Dictionary<string,string>{
                ["foreign-slot-outside-known-tree"]=start+write+Row("10:00:06.0000000","WriteFile",@"D:\Games\GTAIV\save\SGTA400")+end,
                ["own-root-but-unexpected-tree"]=start+write+Row("10:00:06.0000000","WriteFile",docs+@"\Other\Rockstar Games\GTAIV\Profiles\x\SGTA400")+end,
                ["interior-time-before-start"]=start+write+Row("09:59:59.0000000","ReadFile",save)+end,
                ["interior-time-after-exit"]=start+write+Row("10:00:12.0000000","ReadFile",save)+end,
                ["interior-time-malformed"]=start+write+Row("not-a-time","ReadFile",save)+end,
                ["rename-target-unreviewed"]=start+write+Row("10:00:06.0000000","SetRenameInformationFile",save)+end,
                ["foreign-directory-query"]=start+write+Row("10:00:06.0000000","QueryDirectory",story+@"\Rockstar Games")+end,
                ["foreign-save-backup"]=start+write+Row("10:00:06","CreateFile",@"D:\Temp\SGTA400.bak")+end,
                ["unrecognized-protected-operation"]=start+write+Row("10:00:06","UnrecognizedFileOperation",story+@"\file")+end,
                ["direct-slot-without-profile"]=start+write+Row("10:00:06","WriteFile",docs+@"\Rockstar Games\GTA IV\Profiles\SGTA400")+end,
                ["link-target-unreviewed"]=start+write+Row("10:00:06","SetLinkInformationFile",save)+end,
                ["filesystem-control-unreviewed"]=start+write+Row("10:00:06","FileSystemControl",save)+end,
                ["zero-length-only-write"]=start+Row("10:00:05","WriteFile",save,detail:"Offset: 0, Length: 0")+end,
                ["unreviewed-write-length"]=start+write+Row("10:00:06","WriteFile",save,detail:"Offset: 0")+end,
                ["duplicate-write-length"]=start+Row("10:00:05","WriteFile",save,detail:"Length: 0, Length: 4")+end
            };
            var incorrect=new List<string>();
            foreach(var (label,body) in badCases){
                File.WriteAllText(sample,head+body);
                using var file=File.OpenRead(sample);
                using var reader=new StreamReader(file,new System.Text.UTF8Encoding(false,true),true,4096,leaveOpen:true);
                var result=Read(reader,42,TimeSpan.FromHours(10),TimeSpan.FromHours(10)+TimeSpan.FromSeconds(10),docs,local,roaming,story);
                // The production observer must still hold its original handle
                // after TextFieldParser disposes the StreamReader.
                if(!file.CanRead||file.Length==0)throw new InvalidOperationException("Trace handle closed prematurely");
                if(result.LooksConsistent)incorrect.Add(label);
            }
            if(incorrect.Count!=0)throw new InvalidOperationException("Trace false positives: "+string.Join(",",incorrect));
        }finally{Directory.Delete(temp,true);}
        Console.WriteLine("Trace review policy passed; synthetic rows are not runtime evidence.");
        return 0;
    }
}
