// SPDX-License-Identifier: GPL-3.0-only
using System.Diagnostics;

namespace LibertyLink;
internal static class LauncherRelayLifetime {
    // Only the launcher-managed private relay receives this flag. Manual
    // dedicated-server processes intentionally remain independent of stdin.
    internal static bool ValidName(string? name)=>name is not null && name.Length is >=1 and <=32 &&
        char.IsAsciiLetterOrDigit(name[0]) && char.IsAsciiLetterOrDigit(name[^1]) &&
        name.All(c=>char.IsAsciiLetterOrDigit(c)||c is ' ' or '-' or '_');
    internal static ProcessStartInfo StartInfo(string executable,string ip,int port,string name="LibertyLink Session"){
        if(!ValidName(name))throw new ArgumentException("Choose a 1–32 character private LAN display name.",nameof(name));
        var info=new ProcessStartInfo(executable){UseShellExecute=false,CreateNoWindow=true,
            RedirectStandardOutput=true,RedirectStandardError=true,RedirectStandardInput=true};
        info.ArgumentList.Add("--bind");info.ArgumentList.Add(ip);
        info.ArgumentList.Add("--port");info.ArgumentList.Add(port.ToString(System.Globalization.CultureInfo.InvariantCulture));
        info.ArgumentList.Add("--parent-pipe");info.ArgumentList.Add("--name");info.ArgumentList.Add(name);
        return info;
    }
    internal static void Stop(Process child){
        // No other process is targeted. The OS closes this pipe if the parent
        // exits abruptly; the Go child closes both UDP ports on EOF.
        try{child.StandardInput.Close();}catch(InvalidOperationException){}
        catch(IOException){}
        if(child.WaitForExit(750))return;
        try{if(!child.HasExited)child.Kill();}catch(InvalidOperationException) when(child.HasExited){}
        if(!child.WaitForExit(2000))throw new IOException("Local relay did not stop.");
    }
}
