// SPDX-License-Identifier: GPL-3.0-only
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace LibertyLink;

// Preflight only. This observes the exact open Windows file object; it is not
// an I/O hook, runtime save redirect, or a claim that GTA uses the draft.
internal static class WindowsSaveFileEvidence
{
    internal readonly record struct Identity(bool Native, uint Volume, uint IndexHigh, uint IndexLow);
    private const uint FileTypeDisk = 1;
    [StructLayout(LayoutKind.Sequential)]
    struct FileInformation {
        public uint Attributes, CreationLow, CreationHigh, AccessLow, AccessHigh,
            WriteLow, WriteHigh, Volume, SizeHigh, SizeLow, Links, IndexHigh, IndexLow;
    }
    [DllImport("kernel32.dll", SetLastError=true, ExactSpelling=true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool GetFileInformationByHandle(SafeFileHandle file, out FileInformation information);
    [DllImport("kernel32.dll", SetLastError=true, ExactSpelling=true, CharSet=CharSet.Unicode)]
    private static extern uint GetFinalPathNameByHandleW(SafeFileHandle file, StringBuilder path, uint capacity, uint flags);
    [DllImport("kernel32.dll", SetLastError=true, ExactSpelling=true)]
    private static extern uint GetFileType(SafeFileHandle file);

    internal static string RequireDirectoryTree(string path)
    {
        if(!Path.IsPathFullyQualified(path))throw new IOException("Save directories require absolute local paths.");
        string full=Path.TrimEndingDirectorySeparator(Path.GetFullPath(path));
        if(full.StartsWith(@"\\",StringComparison.Ordinal))throw new IOException("Network or device save paths are not supported by this local save preflight.");
        if(OperatingSystem.IsWindows()&&new DriveInfo(Path.GetPathRoot(full)!).DriveType!=DriveType.Fixed)
            throw new IOException("Save preflight requires a local fixed drive.");
        var ancestors=new Stack<string>();
        for(DirectoryInfo? next=new(full);next!=null;next=next.Parent)ancestors.Push(next.FullName);
        foreach(string ancestor in ancestors)
            if((File.GetAttributes(ancestor)&(FileAttributes.Directory|FileAttributes.ReparsePoint))!=FileAttributes.Directory)
                throw new IOException("Save preflight requires real directories without redirection or links.");
        return full;
    }

    // Pure decision policy can be tested on a non-Windows development machine.
    // The production Windows caller must obtain every value from the live handle.
    internal static bool MatchesWindowsEvidence(string expected, string actual, uint attributes, uint links, uint fileType)
    {
        if(fileType!=FileTypeDisk||links!=1||(attributes&(uint)(FileAttributes.Directory|FileAttributes.ReparsePoint))!=0)
            return false;
        if(actual.StartsWith(@"\\?\",StringComparison.Ordinal))actual=actual.Substring(4);
        static bool LocalDosPath(string path)=>path.Length>=4&&char.IsAsciiLetter(path[0])&&path[1]==':'&&path[2]=='\\'&&
            !path.AsSpan(3).Contains(':')&&!path.Contains('\0')&&!path.Contains('/');
        return LocalDosPath(expected)&&LocalDosPath(actual)&&expected.Equals(actual,StringComparison.OrdinalIgnoreCase);
    }

    internal static Identity RequireOpenedFile(FileStream stream, string expectedPath)
    {
        string expected=Path.GetFullPath(expectedPath);
        RequireDirectoryTree(Path.GetDirectoryName(expected)!);
        if((File.GetAttributes(expected)&(FileAttributes.Directory|FileAttributes.ReparsePoint))!=0)
            throw new IOException("Refusing a linked or non-file save entry.");
        // Portable fixtures exercise copy/hash/ancestry logic; they cannot
        // claim the Windows-native file identity witness.
        if(!OperatingSystem.IsWindows())return default;
        var path=new StringBuilder(32768);
        var handle=stream.SafeFileHandle;
        if(!GetFileInformationByHandle(handle,out var info))throw new IOException("Windows save handle identity could not be verified.");
        uint length=GetFinalPathNameByHandleW(handle,path,(uint)path.Capacity,0);
        if(length==0||length>=(uint)path.Capacity)throw new IOException("Windows save handle path could not be verified.");
        if(info.Links!=1)throw new IOException("Refusing a hardlinked or unlinked save entry.");
        if(!MatchesWindowsEvidence(expected,path.ToString(),info.Attributes,info.Links,GetFileType(handle)))
            throw new IOException("Windows save handle path or file type did not match the preflight.");
        return new(true,info.Volume,info.IndexHigh,info.IndexLow);
    }

    // Reopen the expected pathname read-only while the original read-share
    // source handle remains held. A changed path/ancestor or file identity is
    // never accepted based only on equal content.
    internal static void VerifyStillSame(FileStream held,string expectedPath,Identity initial)
    {
        if(RequireOpenedFile(held,expectedPath)!=initial)throw new IOException("Save handle identity changed during preflight.");
        using var current=new FileStream(expectedPath,FileMode.Open,FileAccess.Read,FileShare.Read);
        if(RequireOpenedFile(current,expectedPath)!=initial)throw new IOException("Save path identity changed during preflight.");
    }
}
