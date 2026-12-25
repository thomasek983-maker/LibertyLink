// SPDX-License-Identifier: GPL-3.0-only
using System.Text;
using LibertyLink;
static void Check(bool ok,string message){if(!ok)throw new Exception(message);}
var valid=Encoding.ASCII.GetBytes("192.168.1.4 27890 1 127.0.0.1 0123456789abcdef0123456789abcdef\n");
Check(GameInstall.IsLegacyNativeConfig(valid),"RC.1 config accepted");
var named=Encoding.ASCII.GetBytes("192.168.1.4 27890 1 127.0.0.1 0123456789abcdef0123456789abcdef\r\nMartin\r\n");
Check(GameInstall.IsLegacyNativeConfig(named),"RC.2 config accepted");
foreach(var stringValue in new[]{"not a config\n","127.0.0.1 99999 1 127.0.0.1 0123456789abcdef0123456789abcdef\n","127.0.0.1 27890 1 127.0.0.1 invalid\n","127.0.0.1 27890 1 127.0.0.1 0123456789abcdef0123456789abcdef\nunknown\nextra\n"})Check(!GameInstall.IsLegacyNativeConfig(Encoding.ASCII.GetBytes(stringValue)),"bad config rejected");
var root=Path.Combine(Path.GetTempPath(),"libertylink-config-test-"+Guid.NewGuid().ToString("N"));Directory.CreateDirectory(root);
try {
 var config=Path.Combine(root,"llmp-native-host.txt");File.WriteAllBytes(config,valid);
 var backup=GameInstall.BackupLegacyNativeConfig(config,valid);
 Check(File.ReadAllBytes(backup).SequenceEqual(valid),"backup bytes verified");
 Check(File.ReadAllBytes(config).SequenceEqual(valid),"original not changed by backup");
 bool rejected=false;try{GameInstall.BackupLegacyNativeConfig(config,Encoding.ASCII.GetBytes("invalid"));}catch(IOException){rejected=true;}
 Check(rejected,"unknown config protected");
 Console.WriteLine("Legacy configuration backup tests passed");
}finally{Directory.Delete(root,true);}
