// SPDX-License-Identifier: GPL-3.0-only
namespace LibertyLink;

// One source of truth for all aliases of the same launcher action. The values
// are derived from current UI/relay state and never invoke the game or network.
internal readonly record struct LauncherInputs(bool Busy, bool Launching, bool Closing,
    bool Scanning, bool LoadingInterfaces, bool HasInterface, bool ValidPort,
    bool ValidEndpoint, bool HasGamePath, bool ValidNickname, bool RelayRunning,
    bool RelayStopping, bool ServerSelected, bool HomeServerSelected, bool GameActive);

internal readonly record struct LauncherControlAvailability(LauncherInputs Input)
{
    internal bool Idle => !Input.Busy && !Input.Closing;
    internal bool Edit => Idle;
    internal bool ChooseGame => Idle;
    internal bool MaintainGame => Idle && Input.HasGamePath && !Input.GameActive;
    internal bool SaveCopy => Idle && !Input.GameActive;
    internal bool Scan => Idle && !Input.Scanning && !Input.LoadingInterfaces;
    internal bool Host => Idle && !Input.LoadingInterfaces && Input.HasInterface &&
                          Input.ValidPort && !Input.RelayRunning && !Input.RelayStopping;
    internal bool Stop => Idle && Input.RelayRunning && !Input.RelayStopping;
    internal bool CanLaunch => Idle && !Input.LoadingInterfaces && !Input.RelayStopping &&
                               Input.HasInterface && Input.HasGamePath && Input.ValidNickname && !Input.GameActive;
    internal bool Play => CanLaunch && Input.ValidEndpoint;
    internal bool Join => CanLaunch && !Input.Scanning && Input.ServerSelected;
    internal bool HomeJoin => CanLaunch && !Input.Scanning && Input.HomeServerSelected;
    internal bool SelectServer => Idle && !Input.Scanning;
    internal bool Cancel => !Input.Closing && Input.Launching;
}

// Launcher and build manifest must agree on exact release version. A later
// version bump updates the project version, not UI strings or validation code.
internal static class LauncherRelease
{
    internal static string Version => typeof(LauncherRelease).Assembly.GetName().Version!.ToString(3);
    internal static bool MatchesManifest(string value){
        var lines=value.Split(new[]{'\r','\n'},StringSplitOptions.RemoveEmptyEntries);
        if(lines.Length is not (2 or 3)||lines.Count(line=>line.StartsWith("LibertyLink=",StringComparison.Ordinal))!=1||
           lines.Count(line=>line.StartsWith("Protocol=",StringComparison.Ordinal))!=1||
           !lines.Contains("LibertyLink="+Version)||!lines.Contains("Protocol=LLN3"))return false;
        return lines.Length==2||lines.Any(line=>System.Text.RegularExpressions.Regex.IsMatch(line,@"^AdapterRevision=[A-Za-z0-9._-]{1,80}$"));
    }
}
