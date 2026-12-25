# Local build runners (opt-in)

The private repository owner registers both runners at Settings → Actions → Runners → New self-hosted runner. Use a disposable dedicated VM or isolated non-personal account and a GitHub-generated one-time registration token entered locally; never commit or share the token. Use ephemeral, foreground runners (one job per registration) with custom labels `libertylink-mac-build` and `libertylink-win-build`. Keep the Mac's personal files, keychains, SSH credentials, cloud sync and shared VM folders inaccessible. Only trusted, reviewed repository code should be allowed to execute. The owner must manage runner registration and access.

The optional `trusted-local-build.yml` workflow is manual-only for the isolated Mac runner. Tomáš's separate consolidated CI already targets Windows `libertylink-windows`; this proposal does not change it. It requires the owner to place it on the default branch before it can be manually started; the actual build ref must be the reviewed integration branch. It uses no GitHub-hosted compute, build artifact upload or repository-write token. Output stays in the isolated local workdir for inspection and transfer after testing. Do not mount personal game files or use a game repack as a build input. No automatic PR execution. A runner label is routing, not a security boundary: other workflows from contributors with write access could target it; keep the runner isolated and online only for an expected job.

### Mac

Install Xcode and Apple command line tools, and configure the isolated build account. The manual workflow uses the full Xcode developer directory and installs a pinned Go SDK via GitHub's official setup-go action on the runner itself. It also checks the dedicated account and denies a runner that can traverse the personal home. In an empty runner directory follow GitHub's displayed download/checksum/installation commands for macOS ARM64. Add `--ephemeral --labels libertylink-mac-build` to the displayed config command. Run `./run.sh` only when waiting for a reviewed build.

### Windows

Use a dedicated Windows x64 environment with Visual Studio 2022 C++ desktop workload (Win32), CMake, Git, Python, .NET 8 SDK, Go 1.23+ and Inno Setup 6 if preparing installer binaries. Follow GitHub's displayed download/checksum/installation commands for Windows x64. Add `--ephemeral --labels libertylink-win-build` to the displayed config command and use `run.cmd` for one expected build. Do not run as an administrator or use a shared gaming VM with access to personal files.

When the GitHub-hosted budget is exhausted, use existing local scripts independently if no registered owner runner is available. The runner workflow is not yet enabled or tested against a registered runner.

This workflow is proposed separately from unfinished game features. The repository owner should review only these two infrastructure files and add them to the default and integration branches; do not merge an unfinished integration branch into main solely to install the workflow. Runner configuration should not be started or scheduled until reviewed. The workflow accepts manual dispatch from the two existing collaborators only, and the checkout persist-credentials setting is false. No hosted jobs or artifact storage required.
