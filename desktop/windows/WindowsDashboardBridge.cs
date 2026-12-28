// SPDX-License-Identifier: GPL-3.0-only
using System.Net;
using System.Net.Sockets;
using System.Text.Json;

namespace LibertyLink;

// Strict local process protocol for the packaged Tauri frontend. Only native
// LAN status, installation and the existing WinForms launch path can be requested.
internal static class WindowsDashboardBridge
{
    internal const string Protocol="LibertyLink-LAN-Bridge/2";
    internal sealed record Command(string Action,string GameFolder,string Host="",int Port=0,
        string Bind="",string Nickname="",string Language="en",bool SharedWorld=false);
    internal static Command Parse(string[] args)
    {
        if(args.Length==2&&args[0] is "--tauri-lan-install" or "--tauri-lan-status")
            return new(args[0]=="--tauri-lan-status"?"status":"install",LocalPath(args[1]));
        if(args.Length==4&&args[0]=="--tauri-community-preview"&&args[2] is ("en" or "cs")&&args[3]=="confirmed")
            return new("community",LocalPath(args[1]),Language:args[2]);
        // The optional eighth word is the only accepted extension of the v2 command.
        bool shared=args.Length==8&&args[7]=="shared-world-test";
        if((args.Length!=7&&!shared)||args[0]!="--tauri-lan-play")throw new ArgumentException("Unsupported dashboard request.");
        string folder=LocalPath(args[1]);
        string host=TrustedAddress(args[2]),bind=TrustedAddress(args[4]);
        if(!int.TryParse(args[3],System.Globalization.NumberStyles.None,
            System.Globalization.CultureInfo.InvariantCulture,out int port)||port<1024||port>65535)
            throw new ArgumentException("Invalid LAN port.");
        if(!GameInstall.ValidNickname(args[5])||args[6] is not ("en" or "cs"))
            throw new ArgumentException("Invalid nickname or language.");
        return new("play",folder,host,port,bind,args[5],args[6],shared);
    }
    private static string LocalPath(string path)
    {
        if(string.IsNullOrWhiteSpace(path)||path.Length>32760||!Path.IsPathFullyQualified(path)||
           path.StartsWith(@"\\",StringComparison.Ordinal)||path.StartsWith("//",StringComparison.Ordinal)||
           path.Any(c=>c<' '))throw new ArgumentException("Choose a local GTA IV folder.");
        return GameInstall.Normalize(path);
    }
    internal static string TrustedAddress(string raw)
    {
        if(!IPAddress.TryParse(raw,out var ip)||ip.AddressFamily!=AddressFamily.InterNetwork||raw!=ip.ToString())
            throw new ArgumentException("Use a canonical private LAN IPv4 address.");
        byte[] b=ip.GetAddressBytes();
        if(!(b[0]==10||(b[0]==172&&b[1]>=16&&b[1]<=31)||(b[0]==192&&b[1]==168)||(b[0]==100&&b[1]>=64&&b[1]<=127)))
            throw new ArgumentException("Use a private LAN or virtual-LAN IPv4 address.");
        return ip.ToString();
    }
    internal static void VerifyPayloadManifest(string payload) => GameInstall.VerifyPayloadManifest(payload);
    // Observational only: never create a lock, receipt, config or profile.
    // The usual install/launch path independently rechecks all preconditions.
    internal static string InspectGame(string folder,string payload)
    {
        try {
            folder=GameInstall.Normalize(folder);
            string executable=Path.Combine(folder,"GTAIV.exe");
            if(!File.Exists(executable))return "missingGame";
            string plugins=Path.Combine(folder,"plugins");
            string receipt=Path.Combine(folder,GameInstall.ReceiptPath);
            string asi=Path.Combine(plugins,"iv-coop.asi");
            string config=Path.Combine(folder,GameInstall.ConfigPath);
            // Do not follow redirected game artifacts during a status check.
            foreach(string item in new[]{folder,executable,plugins,receipt,asi,config,Path.Combine(folder,"dinput8.dll")}) {
                if(Path.Exists(item)&&(File.GetAttributes(item)&FileAttributes.ReparsePoint)!=0)
                    return "repairRequired";
            }
            try { GameInstall.Check(folder); }
            catch(InvalidOperationException) { return "unsupportedGame"; }
            catch { return "repairRequired"; }
            try { VerifyPayloadManifest(payload); GameInstall.VerifiedPayloadHash(payload); }
            catch { return "bridgeUnavailable"; }
            if(Path.Exists(receipt)) {
                if(!GameInstall.Installed(folder))return "repairRequired";
                return GameInstall.Current(folder,payload)?"current":"updateRequired";
            }
            if(Path.Exists(asi)||Path.Exists(asi+".disabled")||Path.Exists(config)||
                (Path.Exists(plugins)&&!Directory.Exists(plugins)))
                return "repairRequired";
            return "installRequired";
        } catch { return "repairRequired"; }
    }
    internal static FileStream ExclusiveOperation(){
        // This interprocess exclusion is also used by the original launcher.
        // Never allow two launcher processes to prepare/replace the same game
        // configuration at once. Do not follow a linked lock directory/file.
        string appData=Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        if(string.IsNullOrWhiteSpace(appData)||!Path.IsPathFullyQualified(appData)||
           !Directory.Exists(appData)||(File.GetAttributes(appData)&FileAttributes.ReparsePoint)!=0)
            throw new IOException("Local launcher app-data folder is unavailable or redirected.");
        string root=Path.Combine(appData,"LibertyLink");
        Directory.CreateDirectory(root);
        if((File.GetAttributes(root)&FileAttributes.ReparsePoint)!=0)throw new IOException("Launcher app-data folder is redirected.");
        string file=Path.Combine(root,"native-operation.lock");
        if(File.Exists(file)&&(File.GetAttributes(file)&FileAttributes.ReparsePoint)!=0)throw new IOException("Launcher operation lock is redirected.");
        try{return new FileStream(file,FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None);}
        catch(IOException){throw new IOException("Another LibertyLink game operation is already in progress.");}
    }
    internal static void Write(object value){Console.WriteLine(JsonSerializer.Serialize(value));Console.Out.Flush();}
}
