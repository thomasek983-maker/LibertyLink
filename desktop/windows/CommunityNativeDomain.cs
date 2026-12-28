// SPDX-License-Identifier: GPL-3.0-only
using System.Buffers.Binary;
using System.Text;

namespace LibertyLink;

// Explicit CID2 fixture only. Native messages are typed binary, never raw JSON,
// URLs, credentials, account/profile identifiers or arbitrary action strings.
// Results are descriptive virtual records; no local game effects are authorized.
internal static class CommunityNativeDomain
{
    internal const int MaxCommand = 89;
    internal const int MaxBody = 24 * 1024;
    internal const int HeaderSize = 30;
    private static InvalidDataException Invalid() => new("Invalid Community native domain frame");

    internal static byte[] Greeting(CommunityTransport.PeerKey key, bool domainFixture, bool sceneFixture = false)
    {
        if (!key.Valid)
        {
            if (domainFixture || sceneFixture) throw Invalid();
            return "CIP1"u8.ToArray();
        }
        var header = new byte[28];
        if (domainFixture && sceneFixture) throw Invalid();
        if (sceneFixture) "CWS2"u8.CopyTo(header);
        else if (domainFixture) "CID2"u8.CopyTo(header); else "CIP2"u8.CopyTo(header);
        WriteKey(header.AsSpan(4), key);
        return header;
    }
    private static void WriteKey(Span<byte> b, CommunityTransport.PeerKey key)
    {
        if (b.Length != 24 || !key.Valid || !key.Epoch.TryWriteBytes(b[..16])) throw Invalid();
        BinaryPrimitives.WriteUInt64BigEndian(b[16..], key.Generation);
    }

    // One synchronous exchange belongs to the dedicated IPC worker. No read or
    // domain mutation is scheduled from a main-game frame callback.
    internal static async Task<bool> ExchangeFrameAsync(Stream stream, CommunityTransport transport,
        CommunityTransport.PeerKey key, bool domainFixture, CancellationToken ct, bool sceneFixture = false)
    {
        var op = new byte[1];
        await stream.ReadExactlyAsync(op.AsMemory(),ct).ConfigureAwait(false);
        if (op[0] == (byte)'Q') return false;
        byte[] reply;
        if (op[0] == (byte)'P')
        {
            var position = new byte[12];
            await stream.ReadExactlyAsync(position.AsMemory(),ct).ConfigureAwait(false);
            reply = await CommunityNativePipe.ExchangePositionAsync(transport,key,position,ct).ConfigureAwait(false);
        }
        else if (op[0] == (byte)'W' && sceneFixture && !domainFixture && key.Valid && transport.SupportsScenePipeFixture)
        {
            reply = await ExchangeSceneAsync(transport,key,ct).ConfigureAwait(false);
        }
        else if (op[0] == (byte)'D' && domainFixture && !sceneFixture && key.Valid && transport.SupportsSharedDomainFixture)
        {
            var length = new byte[2];
            await stream.ReadExactlyAsync(length.AsMemory(),ct).ConfigureAwait(false);
            int n = BinaryPrimitives.ReadUInt16BigEndian(length);
            if (n is < 1 or > MaxCommand) throw Invalid();
            var request = new byte[n];
            await stream.ReadExactlyAsync(request.AsMemory(),ct).ConfigureAwait(false);
            reply = await ExchangeAsync(transport,key,request,ct).ConfigureAwait(false);
        }
        else throw Invalid();
        await stream.WriteAsync(reply.AsMemory(),ct).ConfigureAwait(false);
        return true;
    }

    internal static async Task<byte[]> ExchangeSceneAsync(CommunityTransport transport, CommunityTransport.PeerKey key, CancellationToken ct)
    {
        var scene = await transport.ReadSceneFixtureAsync(key,ct).ConfigureAwait(false);
        await transport.EnsureActiveFixtureAsync(ct,key).ConfigureAwait(false);
        var reply = new byte[36];
        reply[0] = (byte)'w';
        WriteKey(reply.AsSpan(1,24),key);
        BinaryPrimitives.WriteUInt64BigEndian(reply.AsSpan(25,8),scene.Tick);
        BinaryPrimitives.WriteUInt16BigEndian(reply.AsSpan(33,2),scene.MinuteOfDay);
        reply[35] = (byte)scene.Weather;
        return reply;
    }

    private static bool Id(string s, bool property=false, bool ownership=false)
    {
        if (ownership) return s.Length==32 && s.All(c => char.IsAsciiDigit(c) || c is >= 'a' and <= 'f');
        if (s.Length is < 1 or > 48) return false;
        if (property) return (char.IsAsciiDigit(s[0]) || s[0] is >= 'a' and <= 'z') &&
            s.All(c => char.IsAsciiDigit(c) || c is >= 'a' and <= 'z' || c is '-' or '_');
        return s.All(c => char.IsAsciiLetterOrDigit(c) || c is '-' or '_');
    }
    private static string ReadId(ReadOnlySpan<byte> data, bool property=false, bool ownership=false)
    {
        foreach (byte b in data) if (b > 0x7f) throw Invalid();
        var s = Encoding.ASCII.GetString(data);
        if (!Id(s,property,ownership)) throw Invalid();
        return s;
    }

    internal static async Task<byte[]> ExchangeAsync(CommunityTransport transport, CommunityTransport.PeerKey key,
        byte[] request, CancellationToken ct)
    {
        if (!key.Valid || !transport.SupportsSharedDomainFixture || request.Length is < 1 or > MaxCommand)
            throw Invalid();
        await transport.EnsureActiveFixtureAsync(ct,key).ConfigureAwait(false);
        byte op = request[0];
        byte[] reply;
        if (op is >= 3 and <= 6)
        {
            if (request.Length < 10) throw Invalid();
            ulong revision = BinaryPrimitives.ReadUInt64BigEndian(request.AsSpan(1));
            if (revision>9007199254740990UL) throw Invalid();
            string id = ReadId(request.AsSpan(9),property:op<=4,ownership:op>=5);
            // Typed methods enforce a fresh property read and exact revision.
            var result = await (op switch
            {
                3 => transport.ClaimApartmentAsync(revision,id,ct),
                4 => transport.ClaimGarageAsync(revision,id,ct),
                5 => transport.ReleaseApartmentAsync(revision,id,ct),
                6 => transport.ReleaseGarageAsync(revision,id,ct),
                _ => throw Invalid()
            }).ConfigureAwait(false);
            reply = Encode(key,op,result,WriteProperties);
        }
        else if (op==12)
        {
            if (request.Length < 42) throw Invalid();
            ulong revision = BinaryPrimitives.ReadUInt64BigEndian(request.AsSpan(1));
            if (revision>9007199254740990UL) throw Invalid();
            string ownership = ReadId(request.AsSpan(9,32),ownership:true);
            string target = ReadId(request.AsSpan(41),property:true);
            reply = Encode(key,op,await transport.TransferGarageAsync(revision,ownership,target,ct).ConfigureAwait(false),WriteProperties);
        }
        else if (op==10)
        {
            string route = ReadId(request.AsSpan(1));
            reply = Encode(key,op,await transport.StartActivityAsync(route,ct).ConfigureAwait(false),WriteActivity);
        }
        else
        {
            if (request.Length!=1) throw Invalid();
            reply = op switch
            {
                1 => Encode(key,op,await transport.ReadPropertiesAsync(ct).ConfigureAwait(false),WriteProperties),
                2 => Encode(key,op,await transport.ReadPropertyCatalogAsync(ct).ConfigureAwait(false),WriteCatalog),
                7 => Encode(key,op,await transport.ListActivitiesAsync(ct).ConfigureAwait(false),WriteRoutes),
                8 => Encode(key,op,await transport.ReadActivityStatusAsync(ct).ConfigureAwait(false),WriteActivity),
                9 => Encode(key,op,await transport.ReadActivityProfileAsync(ct).ConfigureAwait(false),WriteProfile),
                11 => Encode(key,op,await transport.AbortActivityAsync(ct).ConfigureAwait(false),WriteActivity),
                _ => throw Invalid()
            };
        }
        // If the account changed, the transport failed or the generation was
        // replaced, never deliver a stale native response.
        await transport.EnsureActiveFixtureAsync(ct,key).ConfigureAwait(false);
        return reply;
    }

    // Only exact typed fields from the managed, schema-validated TLS result can
    // cross IPC. Deliberately omit labels, coordinates, game handles and run IDs.
    private sealed class Writer
    {
        private readonly MemoryStream body = new();
        internal byte[] Bytes() => body.ToArray();
        internal void U8(int n)
        {
            if (n is < 0 or > byte.MaxValue || body.Length>=MaxBody) throw Invalid();
            body.WriteByte((byte)n);
        }
        internal void U16(int n)
        {
            if (n is < 0 or > ushort.MaxValue) throw Invalid();
            U8(n>>8);U8(n&255);
        }
        internal void U32(int n)
        {
            if (n<0) throw Invalid();
            for(int shift=24;shift>=0;shift-=8)U8((n>>shift)&255);
        }
        internal void U64(ulong n)
        {
            for(int shift=56;shift>=0;shift-=8)U8((int)((n>>shift)&255));
        }
        internal void Id(string s,bool property=false,bool ownership=false)
        {
            if (!CommunityNativeDomain.Id(s,property,ownership)) throw Invalid();
            U8(s.Length);foreach(char c in s)U8(c);
        }
        internal void Count(int n,int max)
        {
            if (n<0||n>max)throw Invalid();
            U16(n);
        }
    }

    private static byte[] Encode<T>(CommunityTransport.PeerKey key,byte op,
        CommunityTransport.DomainResult<T> result,Action<Writer,T> write) where T:class
    {
        if (!Enum.IsDefined(result.Status) || (result.Status==CommunityTransport.DomainStatus.Ok)!=(result.Value!=null))throw Invalid();
        var writer=new Writer();
        if(result.Value!=null)write(writer,result.Value);
        var data=writer.Bytes();
        if(data.Length>MaxBody || (result.Status==CommunityTransport.DomainStatus.Ok && data.Length==0))throw Invalid();
        var response=new byte[HeaderSize+data.Length];
        response[0]=(byte)'d';response[1]=op;
        BinaryPrimitives.WriteUInt16BigEndian(response.AsSpan(2), (ushort)result.Status);
        BinaryPrimitives.WriteUInt16BigEndian(response.AsSpan(4), (ushort)data.Length);
        WriteKey(response.AsSpan(6,24),key);
        data.CopyTo(response,HeaderSize);
        return response;
    }
    private static void WriteProperties(Writer w,CommunityTransport.PropertyState s)
    {
        if(s.NativeEffects||s.Revision>9007199254740990UL||s.Vehicles.Count>16)throw Invalid();
        w.U64(s.Revision);
        void Owned(CommunityTransport.PropertyOwnership? x,bool garage)
        {
            w.U8(x==null?0:1);
            if(x==null)return;
            w.Id(x.Id,property:true);w.Id(x.OwnershipId,ownership:true);
            if(garage)w.U8(x.Capacity??0); // unavailable former catalog slot = 0
        }
        Owned(s.Apartment,false);Owned(s.Garage,true);
        w.U8(s.Vehicles.Count); // virtual ledger summary, never model spawn
    }
    private static void WriteCatalog(Writer w,CommunityTransport.PropertyCatalog c)
    {
        void Group(IReadOnlyList<CommunityTransport.CatalogItem> items,bool garage,bool availability)
        {
            w.Count(items.Count,128);
            foreach(var x in items)
            {
                w.Id(x.Id,property:true);
                if(availability)w.U8(x.Available==true?1:0);
                if(garage)w.U8(x.Capacity??throw Invalid());
            }
        }
        Group(c.Apartments,false,true);Group(c.Garages,true,true);Group(c.VehicleModels,false,false);
    }
    private static int Kind(CommunityTransport.ActivityKind k)=>k switch
    {
        CommunityTransport.ActivityKind.Taxi=>1,CommunityTransport.ActivityKind.Cargo=>2,
        CommunityTransport.ActivityKind.Race=>3,CommunityTransport.ActivityKind.CheckpointSprint=>4,_=>throw Invalid()
    };
    private static void WriteRoutes(Writer w,CommunityTransport.ActivityCatalog c)
    {
        w.Count(c.Routes.Count,128);
        foreach(var x in c.Routes)
        {
            w.Id(x.Id);w.U8(Kind(x.Kind));w.U32(x.TimeLimitMs);w.U32(x.Points);
            w.U8(x.Checkpoints.Count); // only count; no client-native target coordinates
        }
    }
    private static void WriteActivity(Writer w,CommunityTransport.ActivityStatus a)
    {
        if(a.Active is { } active)
        {
            if(a.LastResult!=null)throw Invalid();
            w.U8(1);w.Id(active.RouteId);w.U8(Kind(active.Kind));w.U8(active.NextCheckpoint);
            w.U8(active.Checkpoints);w.U32(active.RemainingMs);
        }
        else if(a.LastResult is { } end)
        {
            w.U8(2);
            // Numeric status mapping is frozen by the local protocol, not Enum ordinal.
            w.U8(end.Status switch {
                CommunityTransport.ActivityEnd.SampleGap=>1,CommunityTransport.ActivityEnd.Expired=>2,
                CommunityTransport.ActivityEnd.NotCredited=>3,CommunityTransport.ActivityEnd.UnsafeOrStale=>4,
                CommunityTransport.ActivityEnd.VehicleOrRoleChanged=>5,CommunityTransport.ActivityEnd.MovementDiscontinuity=>6,
                CommunityTransport.ActivityEnd.Aborted=>7,CommunityTransport.ActivityEnd.AdapterInvalidated=>8,
                CommunityTransport.ActivityEnd.Disconnected=>9,CommunityTransport.ActivityEnd.Completed=>10,_=>throw Invalid()
            });
            if(end.Status==CommunityTransport.ActivityEnd.Completed)
            {
                if(end.Receipt is not { } receipt)throw Invalid();
                w.Id(receipt.RouteId);w.U8(Kind(receipt.Kind));w.U32(receipt.Points);w.U32(receipt.ElapsedMs);
            }
            else if(end.Receipt!=null)throw Invalid();
        }
        else w.U8(0);
    }
    private static void WriteProfile(Writer w,CommunityTransport.ActivityProfile p)
    {
        w.U32(p.Points);w.U16(p.Completions);w.Count(p.Best.Count,2048);
        // No per-route history on IPC. The managed view retains it.
    }
}
