// SPDX-License-Identifier: GPL-3.0-only
using System.Buffers.Binary;
using System.Diagnostics;
using System.IO.MemoryMappedFiles;
using System.Text;

namespace LibertyLink;

// A volatile, session-local discovery descriptor, not authentication.
// The actual CurrentUserOnly random pipe still verifies the exact new
// GTA image/path/hash, OS PID/session and process lifetime before admission.
internal sealed class CommunityPreviewRendezvous : IDisposable
{
    internal const string MappingName=@"Local\LibertyLink-Community-Preview-v1";
    internal const int DescriptorSize=64;
    internal const int WindowMs=CommunityNativePipe.OfficialPreviewWindowMs;
    private readonly MemoryMappedFile mapping;

    internal static byte[] Encode(string pipeName,uint launcherPid,long createdFileTime,long deadline)
    {
        if(pipeName.Length!=38||!pipeName.StartsWith("llct1-",StringComparison.Ordinal)||
           !pipeName.Skip(6).All(c=>c is >= '0' and <= '9' or >= 'a' and <= 'f')||
           launcherPid==0||createdFileTime<=0||deadline<=0)
            throw new ArgumentException("Invalid Community preview descriptor.");
        var bytes=new byte[DescriptorSize];
        "LCP1"u8.CopyTo(bytes);
        BinaryPrimitives.WriteUInt32LittleEndian(bytes.AsSpan(4,4),launcherPid);
        BinaryPrimitives.WriteUInt64LittleEndian(bytes.AsSpan(8,8),checked((ulong)createdFileTime));
        BinaryPrimitives.WriteUInt64LittleEndian(bytes.AsSpan(16,8),checked((ulong)deadline));
        Encoding.ASCII.GetBytes(pipeName.AsSpan(),bytes.AsSpan(24,38));
        return bytes;
    }

    internal CommunityPreviewRendezvous(string pipeName)
    {
        using var launcher=Process.GetCurrentProcess();
        var bytes=Encode(pipeName,checked((uint)launcher.Id),launcher.StartTime.ToUniversalTime().ToFileTimeUtc(),
            checked(Environment.TickCount64+WindowMs));
        // Never open, replace, or extend an existing mapping. No credentials,
        // paths, or files persist. Windows removes it when all handles close.
        mapping=MemoryMappedFile.CreateNew(MappingName,DescriptorSize,MemoryMappedFileAccess.ReadWrite);
        try {
            using var view=mapping.CreateViewAccessor(0,DescriptorSize,MemoryMappedFileAccess.ReadWrite);
            view.WriteArray(0,bytes,0,bytes.Length);
            view.Flush();
        } catch {mapping.Dispose();throw;}
    }

    public void Dispose()=>mapping.Dispose();
}
