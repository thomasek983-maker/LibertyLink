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
        int ProtectedPathAccesses,int OtherSavePathAccesses,int UnresolvedFilePaths,bool LooksConsistent);

    internal static bool Within(string root,string path)=>
        root.Equals(path,StringComparison.OrdinalIgnoreCase)||path.StartsWith(root.EndsWith('\\')?root:root+"\\",StringComparison.OrdinalIgnoreCase);

    static bool Near(string time,TimeSpan observed){
        string[] formats={"HH:mm:ss.fffffff","H:mm:ss.fffffff","h:mm:ss.fffffff tt","hh:mm:ss.fffffff tt","HH:mm:ss","h:mm:ss tt"};
        if(!DateTime.TryParseExact(time,formats,CultureInfo.InvariantCulture,DateTimeStyles.None,out var parsed))return false;
        double delta=Math.Abs((parsed.TimeOfDay-observed).TotalSeconds);
        return Math.Min(delta,86400-delta)<=5;
    }
    static bool IsSavePath(string path)
    {
        string[] parts=path.Split('\\');
        return parts.Any(x=>x.Equals("savegames",StringComparison.OrdinalIgnoreCase)||x.Equals("Profiles",StringComparison.OrdinalIgnoreCase))&&
            parts.Any(x=>x.Equals("GTA IV",StringComparison.OrdinalIgnoreCase)||x.Equals("GTAIV",StringComparison.OrdinalIgnoreCase))&&
            parts.Any(x=>x.Equals("Rockstar Games",StringComparison.OrdinalIgnoreCase));
    }
    static bool IsGtaSaveSlot(string path)
    {
        string leaf=path[(path.LastIndexOf('\\')+1)..];
        return leaf.Length==7&&leaf.StartsWith("SGTA4",StringComparison.OrdinalIgnoreCase)&&
            char.IsAsciiDigit(leaf[5])&&char.IsAsciiDigit(leaf[6]);
    }
    static bool IsFileOperation(string op)=>op is "CreateFile" or "ReadFile" or "WriteFile" or "QueryOpen" or "CloseFile" or "Cleanup"||
        op.StartsWith("Set",StringComparison.Ordinal)||op.StartsWith("Query",StringComparison.Ordinal)&&op.EndsWith("File",StringComparison.Ordinal);

    internal static Result Read(TextReader input,uint pid,TimeSpan created,TimeSpan exited,string docs,string local,string roaming,string story)
    {
        using var csv=new TextFieldParser(input){HasFieldsEnclosedInQuotes=true,TrimWhiteSpace=false};
        csv.SetDelimiters(",");
        string[] header=csv.ReadFields()??throw new IOException("Missing trace header");
        string[] required={"Time of Day","Process Name","PID","Operation","Path","Result"};
        if(header.Length>16||header.Distinct(StringComparer.Ordinal).Count()!=header.Length||
            required.Any(f=>!header.Contains(f,StringComparer.Ordinal)))throw new IOException("Unrecognized Process Monitor CSV");
        int idx(string value)=>Array.IndexOf(header,value);
        int time=idx(required[0]),name=idx(required[1]),id=idx(required[2]),operation=idx(required[3]),path=idx(required[4]),outcome=idx(required[5]);
        int rows=0,starts=0,exits=0,reads=0,writes=0,protectedPaths=0,other=0,unresolved=0;
        bool active=false,ordered=true,timeMatch=true;
        while(!csv.EndOfData)
        {
            string[] fields=csv.ReadFields()??throw new IOException("Malformed trace");
            if(++rows>MaxRows||fields.Length!=header.Length||fields.Any(f=>f.Length>32760))
                throw new IOException("Trace bounds exceeded");
            if(!fields[name].Equals("GTAIV.exe",StringComparison.OrdinalIgnoreCase)||!uint.TryParse(fields[id],NumberStyles.None,CultureInfo.InvariantCulture,out uint rowPid)||rowPid!=pid)
                throw new IOException("Export must contain only the observed GTA process");
            string op=fields[operation];
            if(op=="Process Start"){starts++;ordered&=!active&&exits==0;active=true;timeMatch&=Near(fields[time],created);continue;}
            if(op=="Process Exit"){exits++;ordered&=active;active=false;timeMatch&=Near(fields[time],exited);continue;}
            if(!active)ordered=false;
            if(!IsFileOperation(op))continue;
            string? canonical=WindowsCommunityProfile.CanonicalDrivePath(fields[path]);
            if(canonical is null){unresolved++;continue;}
            if(Within(story,canonical)){protectedPaths++;continue;}
            if(!IsSavePath(canonical))continue;
            bool own=Within(docs,canonical)||Within(local,canonical)||Within(roaming,canonical);
            if(!own){other++;continue;}
            if(fields[outcome]=="SUCCESS"&&IsGtaSaveSlot(canonical)){
                if(op=="ReadFile")reads++;
                if(op=="WriteFile")writes++;
            }
        }
        bool consistent=rows>0&&starts==1&&exits==1&&ordered&&timeMatch&&!active&&writes>0&&
            protectedPaths==0&&other==0&&unresolved==0;
        return new(rows,starts,exits,reads,writes,protectedPaths,other,unresolved,consistent);
    }

    internal static int SelfTest(){
        const string docs=@"C:\Users\Disposable\Documents",local=@"C:\Users\Disposable\AppData\Local",
            roaming=@"C:\Users\Disposable\AppData\Roaming",story=@"C:\Users\Story";
        const string head="Time of Day,Process Name,PID,Operation,Path,Result,Detail\n";
        string Row(string time,string op,string path,string result="SUCCESS",int pid=42)=>$"{time},GTAIV.exe,{pid},{op},\"{path}\",{result},\n";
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
        Console.WriteLine("Trace review policy passed; synthetic rows are not runtime evidence.");
        return 0;
    }
}
