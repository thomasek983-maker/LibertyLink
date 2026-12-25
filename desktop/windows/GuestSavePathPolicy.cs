// SPDX-License-Identifier: GPL-3.0-only
using System.Text.RegularExpressions;
namespace LibertyLink;

internal enum GuestSaveRouteKind { OutsideProfiles, RedirectSlot, Refuse }
internal readonly record struct GuestSaveRoute(GuestSaveRouteKind Kind, string? Destination);

// Pure lexical preflight for a future, independently verified native hook.
// This is NOT a filesystem hook, and the launcher does not use it to start GTA.
// It identifies only complete absolute known-slot paths, never arbitrary file
// paths or unsupported relative/device/ADS aliases.
internal static class GuestSavePathPolicy
{
    private static readonly Regex ProfileName=new(@"^[0-9A-Fa-f]{8,16}\z",RegexOptions.CultureInvariant);
    private static readonly Regex SlotName=new(@"^SGTA4[0-9]{2}\z",RegexOptions.IgnoreCase|RegexOptions.CultureInvariant);
    private static GuestSaveRoute Refuse => new(GuestSaveRouteKind.Refuse,null);
    private static bool Nested(string root,string path) =>
        path.Equals(root,StringComparison.OrdinalIgnoreCase)||
        path.StartsWith(root+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase);

    internal static GuestSaveRoute Assess(string originalProfiles,string guestProfiles,string requested)
    {
        try {
            if(!Path.IsPathFullyQualified(originalProfiles)||!Path.IsPathFullyQualified(guestProfiles)||
               !Path.IsPathFullyQualified(requested)||requested.StartsWith(@"\\",StringComparison.Ordinal)||
               originalProfiles.StartsWith(@"\\",StringComparison.Ordinal)||guestProfiles.StartsWith(@"\\",StringComparison.Ordinal))
                return Refuse;
            string original=Path.TrimEndingDirectorySeparator(Path.GetFullPath(originalProfiles));
            string guest=Path.TrimEndingDirectorySeparator(Path.GetFullPath(guestProfiles));
            if(Nested(original,guest)||Nested(guest,original))return Refuse;
            // Do not normalize aliases containing traversal, NTFS streams,
            // embedded NUL or trailing spaces/dots into a seemingly safe slot.
            string tail=requested.Substring(Path.GetPathRoot(requested)!.Length);
            if(tail.IndexOfAny(new[]{':','\0'})>=0||tail.Split(new[]{Path.DirectorySeparatorChar,Path.AltDirectorySeparatorChar})
                .Any(part=>part=="."||part==".."||part.EndsWith(' ')||part.EndsWith('.')))
                return Refuse;
            string full=Path.GetFullPath(requested);
            if(!Nested(original,full))return new(GuestSaveRouteKind.OutsideProfiles,null);
            string relative=Path.GetRelativePath(original,full);
            string[] parts=relative.Split(new[]{Path.DirectorySeparatorChar,Path.AltDirectorySeparatorChar});
            if(parts.Length!=2||!ProfileName.IsMatch(parts[0])||!SlotName.IsMatch(parts[1]))return Refuse;
            string mapped=Path.GetFullPath(Path.Combine(guest,parts[0],parts[1]));
            if(!Nested(guest,mapped)||Nested(original,mapped))return Refuse;
            return new(GuestSaveRouteKind.RedirectSlot,mapped);
        }catch(ArgumentException){return Refuse;}
        catch(NotSupportedException){return Refuse;}
    }
}
