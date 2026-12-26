// SPDX-License-Identifier: GPL-3.0-only
using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using LibertyLink;

if(args.Length!=1)throw new ArgumentException("Supply the exact built Go relay.");
static UdpClient Bind(int port=0)=>new(new IPEndPoint(IPAddress.Loopback,port));
static int Port(UdpClient socket)=>((IPEndPoint)socket.Client.LocalEndPoint!).Port;
static void Require(bool value,string message){if(!value)throw new Exception(message);}
Require(LauncherRelayLifetime.ValidName("Friends-LAN_2"),"Valid display name refused");
foreach(var bad in new string?[]{null,""," leading","trailing-","bad/name","bad\nname","Příliš",new string('a',33)})
    Require(!LauncherRelayLifetime.ValidName(bad),"Invalid display name accepted");
// Do not use the fixed discovery port in this disposable fixture.
for(int pass=0;pass<2;pass++){
    int game,discovery;
    using(var a=Bind())using(var b=Bind()){game=Port(a);discovery=Port(b);}
    var info=LauncherRelayLifetime.StartInfo(args[0],"127.0.0.1",game,"Fixture Friends");
    info.ArgumentList.Add("--discovery-port");info.ArgumentList.Add(discovery.ToString());
    using var child=Process.Start(info)??throw new Exception("Relay did not start");
    try{
        using var limit=new CancellationTokenSource(TimeSpan.FromSeconds(5));
        string? first=await child.StandardOutput.ReadLineAsync(limit.Token);
        string? second=await child.StandardOutput.ReadLineAsync(limit.Token);
        Require(first?.Contains($"listening 127.0.0.1:{game} ")==true&&second==$"Discovery UDP {discovery}","Both UDP binds not confirmed");
        Require(!child.HasExited,"Relay exited before lifetime pipe closure");
        if(pass==0){child.StandardInput.Close();await child.WaitForExitAsync(limit.Token);}
        else LauncherRelayLifetime.Stop(child);
        Require(child.ExitCode==0,"Parent EOF must shut down normally without kill");
        using var gameSocket=Bind(game);using var discoverySocket=Bind(discovery);
    }finally{if(!child.HasExited)LauncherRelayLifetime.Stop(child);}
}
// Manual matching relay is not told to watch stdin; closing it must not
// terminate the server. Terminate precisely this disposable child afterward.
int manualPort;using(var a=Bind())manualPort=Port(a);
var manualInfo=new ProcessStartInfo(args[0]){UseShellExecute=false,RedirectStandardInput=true,RedirectStandardOutput=true};
manualInfo.ArgumentList.Add("--bind");manualInfo.ArgumentList.Add("127.0.0.1");
manualInfo.ArgumentList.Add("--port");manualInfo.ArgumentList.Add(manualPort.ToString());
manualInfo.ArgumentList.Add("--discovery-port");manualInfo.ArgumentList.Add("0");
using(var manual=Process.Start(manualInfo)??throw new Exception("Manual relay did not start")){
    try{
        using var limit=new CancellationTokenSource(TimeSpan.FromSeconds(5));
        Require((await manual.StandardOutput.ReadLineAsync(limit.Token))?.Contains($"listening 127.0.0.1:{manualPort} ")==true,"Manual relay bind not confirmed");
        manual.StandardInput.Close();await Task.Delay(350,limit.Token);
        Require(!manual.HasExited,"Manual relay must ignore stdin closure");
    }finally{if(!manual.HasExited){manual.Kill();manual.WaitForExit(2000);}}
}
Console.WriteLine("Actual C#/Go relay parent EOF, explicit stop and manual independence passed (no game). ");
