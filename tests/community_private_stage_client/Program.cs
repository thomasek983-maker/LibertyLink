// SPDX-License-Identifier: GPL-3.0-only
// Explicit isolated stage client. No game launch, production credentials,
// local save profile, machine-wide trust changes or public endpoint.
using System.Net;
using System.Net.Http.Json;
using System.Net.Security;
using System.Security.Authentication;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using System.Text.Json;

namespace LibertyLink;
internal sealed partial class Launcher { }
internal static class StagePeer
{
    static async Task<JsonElement> Request(HttpClient client, HttpMethod method, Uri url, object? body, string? bearer, CancellationToken ct)
    {
        using var request=new HttpRequestMessage(method,url);
        if(body!=null){request.Content=new ByteArrayContent(JsonSerializer.SerializeToUtf8Bytes(body));request.Content.Headers.ContentType=new System.Net.Http.Headers.MediaTypeHeaderValue("application/json");}
        if(bearer!=null)request.Headers.Authorization=new System.Net.Http.Headers.AuthenticationHeaderValue("Bearer",bearer);
        using var response=await client.SendAsync(request,ct);
        if(response.StatusCode is not (HttpStatusCode.OK or HttpStatusCode.Created))throw new InvalidDataException("Stage request refused");
        return await response.Content.ReadFromJsonAsync<JsonElement>(cancellationToken:ct);
    }
    static int Port(string arg)=>int.TryParse(arg,out int p)&&p is >=1024 and <=65535?p:throw new InvalidDataException("Invalid stage port");
    static async Task Main(string[] args)
    {
        try
        {
            if(args.Length!=4)throw new InvalidDataException("Explicit API port, relay port, certificate DER and SHA256 required");
            int api=Port(args[0]),relay=Port(args[1]);if(api==relay)throw new InvalidDataException("Distinct stage endpoints required");
            byte[] der=File.ReadAllBytes(args[2]);if(der.Length is <128 or >16384||!Convert.ToHexString(SHA256.HashData(der)).Equals(args[3],StringComparison.OrdinalIgnoreCase))throw new AuthenticationException("Out-of-band pin mismatch");
            using var cert=new X509Certificate2(der);
            using var handler=new SocketsHttpHandler{AllowAutoRedirect=false,UseProxy=false,UseCookies=false};
            handler.SslOptions=new SslClientAuthenticationOptions{
                EnabledSslProtocols=SslProtocols.Tls13,
                CertificateChainPolicy=new X509ChainPolicy{TrustMode=X509ChainTrustMode.CustomRootTrust,RevocationMode=X509RevocationMode.NoCheck,DisableCertificateDownloads=true},
                RemoteCertificateValidationCallback=(_,leaf,_,errors)=>errors==SslPolicyErrors.None&&leaf!=null&&CryptographicOperations.FixedTimeEquals(leaf.GetRawCertData(),der)
            };
            handler.SslOptions.CertificateChainPolicy.CustomTrustStore.Add(cert);
            handler.SslOptions.CertificateChainPolicy.ApplicationPolicy.Add(new Oid("1.3.6.1.5.5.7.3.1"));
            using var http=new HttpClient(handler){Timeout=TimeSpan.FromSeconds(8),MaxResponseContentBufferSize=65536};
            using var limit=new CancellationTokenSource(TimeSpan.FromMinutes(2));var ct=limit.Token;
            var origin=new Uri($"https://127.0.0.1:{api}/");
            var health=await Request(http,HttpMethod.Get,new Uri(origin,"health"),null,null,ct);
            var list=await Request(http,HttpMethod.Get,new Uri(origin,"v1/servers"),null,null,ct);
            var directory=Launcher.ValidateCommunityDirectory(health,list);
            if(!directory.RegistrationOpen||directory.Row.GetProperty("online").GetBoolean()||directory.Row.GetProperty("joinable").GetBoolean())throw new InvalidDataException("Expected isolated stage");
            var name=Console.ReadLine();var password=Console.ReadLine(); // disposable stage test credentials on stdin only
            if(name==null||password==null)throw new InvalidDataException("Stage credentials required");
            var auth=await Request(http,HttpMethod.Post,new Uri(origin,"v1/accounts"),new{username=name,password},null,ct);
            string? bearer=auth.GetProperty("token").GetString();string? id=auth.GetProperty("account").GetProperty("id").GetString();
            if(bearer is not {Length:43}||id is not {Length:32})throw new InvalidDataException("Invalid stage account");
            bool active=true;
            await using var transport=new CommunityTransport(async(challenge,previous,cancel)=>{
                if(!active)throw new InvalidOperationException();
                var profile=await Request(http,HttpMethod.Get,new Uri(origin,"v1/me"),null,bearer,cancel);
                if(profile.GetProperty("id").GetString()!=id)throw new InvalidDataException("Stage account changed");
                var reply=await Request(http,HttpMethod.Post,new Uri(origin,"v1/entry"),new{version=1,server="official-community",context="Community",mode="Freeroam",challenge,previous},bearer,cancel);
                if(reply.GetProperty("challenge").GetString()!=challenge||reply.GetProperty("previous").GetString()!=previous||reply.GetProperty("server").GetString()!="official-community"||reply.GetProperty("context").GetString()!="Community"||reply.GetProperty("mode").GetString()!="Freeroam"||reply.GetProperty("version").GetInt32()!=1||reply.GetProperty("expiresInMs").GetInt32()!=30000)throw new InvalidDataException("Stage ticket scope mismatch");
                return reply.GetProperty("ticket").GetString()??throw new InvalidDataException();
            },()=>active,generationWire:true,sharedGeneration:true,stageLeafDer:der);
            await transport.JoinFixtureAsync(relay,ct);var key=await transport.ClaimPipeFixtureAsync(ct);
            Console.WriteLine("READY");Console.Out.Flush();
            for(int i=0;i<32;i++){
                var command=await Console.In.ReadLineAsync(ct);
                if(command=="POSE"){
                    var peers=await transport.ExchangeFixturePoseAsync(new CommunityTransport.Pose(1,2,3),ct,key);
                    Console.WriteLine("PEERS "+peers.Count);Console.Out.Flush();
                }else if(command=="PROFILE"){
                    var p=await transport.ReadActivityProfileAsync(ct);
                    if(p.Status!=CommunityTransport.DomainStatus.Unavailable||p.Value!=null)throw new InvalidDataException("Stage activities must remain disabled");
                    Console.WriteLine("PROFILE DISABLED");Console.Out.Flush();
                }else if(command=="PROPERTIES"){
                    var v=await transport.ReadPropertiesAsync(ct);
                    if(v.Value is not {NativeEffects:false})throw new InvalidDataException("Stage property native effects refused");
                    Console.WriteLine("PROPERTIES VIRTUAL");Console.Out.Flush();
                }else if(command=="QUIT"){
                    await transport.LeaveAsync();await Request(http,HttpMethod.Post,new Uri(origin,"v1/logout"),new{},bearer,ct);active=false;
                    Console.WriteLine("QUIT");return;
                }else throw new InvalidDataException("Unknown stage action");
            }
            throw new InvalidDataException("Stage command limit");
        }catch(Exception e){Console.Error.WriteLine("Private stage refused: "+e.GetType().Name);Environment.ExitCode=2;}
    }
}
