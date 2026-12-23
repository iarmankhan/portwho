# Portwho

Port 3000 already in use? Run `portwho 3000` to see the process, project, Git branch, PID and uptime. Press **K** to review what will stop, then **Y** to confirm. Press **O** to open the project folder or **Q** to leave everything running.

```sh
portwho                 # Browse local TCP listeners
portwho watch --here    # Watch this checkout as dev servers come and go
portwho free 3000       # Review and stop the process using port 3000
portwho next 3000       # Find a port without stopping anything
```

In the dashboard, use **↑ ↓** to move, **/** to search, **Enter** to apply, **Esc** to clear and **R** to refresh. Search matches ports, PIDs, addresses, process names and paths. Piping output keeps the plain table. Use `--json` or `--pid` in scripts.

## Install

On Apple silicon (macOS 15+) or Linux x86-64 or ARM64, install from [the Homebrew tap](https://github.com/iarmankhan/homebrew-tap/blob/main/Formula/portwho.rb).

```sh
brew install iarmankhan/tap/portwho
portwho --version
```

Already installed? Run `brew update && brew upgrade iarmankhan/tap/portwho`. The interactive commands require v0.2.0 or later.

### Build from source

Build the interactive version from source with [Blood](https://blood-lang.org/) 0.0.19.

```sh
git clone https://github.com/iarmankhan/portwho.git
cd portwho
blood build --release -o portwho
./portwho --help
```

### Manual installation

Get the archive and matching `.sha256` for your platform from [GitHub Releases](https://github.com/iarmankhan/portwho/releases). Use `macos-arm64` on Apple silicon. The Linux builds target Ubuntu 24.04 or compatible glibc systems. For example, on Linux x86-64, run these commands from the download directory.

```sh
shasum -a 256 -c portwho-0.2.0-linux-x86_64.sha256
tar -xzf portwho-0.2.0-linux-x86_64.tar.gz
mkdir -p "$HOME/.local/bin"
install -m 755 portwho-0.2.0-linux-x86_64/portwho "$HOME/.local/bin/"
export PATH="$HOME/.local/bin:$PATH"
portwho --version
```

Linux uses iproute2's `ss` with `/proc`, falling back to `lsof` when `ss` is missing. macOS uses the system `lsof`. This checkout looks up working directories only for matching processes, using procfs on Linux and a small C adapter for `proc_pidinfo` on macOS. If the process exits or its directory is inaccessible, the working directory is unavailable. Portwho runs the system tools directly and handles owner checks, project discovery, filtering and formatting in Blood.

## Usage

| Command | Result |
| --- | --- |
| `portwho` | Browse visible listening TCP sockets |
| `portwho watch` | Refresh the dashboard every second |
| `portwho kill 3000 8080` | Review all owners of both ports and send SIGTERM once per process |
| `portwho free 3000` | Alias for `portwho kill 3000` |
| `portwho kill --here` | Review every visible listener in the current project |
| `portwho kill 3000 --force` | Confirm a SIGKILL, which skips graceful shutdown |
| `portwho next 3000` | Print the first bindable TCP port at or above 3000 |
| `portwho 3000 --full` | Owners of port 3000 with full project paths |
| `portwho --here` | Current Git worktree or package only |
| `portwho --project ../frontend --json` | Structured results for another checkout |
| `portwho --here --pid` | One line per distinct visible PID, no header |
| `portwho 8080 --lsof` | Force the lsof backend |

Project filters accept existing directories, resolve symlinks and match the exact project root. They fail if no project can be identified. Choose one output option from `--json`, `--pid` and `--full`. A successful empty query returns `[]` in JSON or no lines in PID mode. An empty result cannot establish that a port is available to bind.

## What stops when you press K?

Portwho stops the **whole process**. The review lists its other visible listening ports too. In the dashboard, K selects one owner. A command like `portwho free 3000` selects all visible owners of that port. Add `--here` to restrict the selection to this checkout. A project may include databases and other long-running services. Review the PIDs and paths before confirming.

Stop commands require an interactive terminal and a fresh Y keypress, even with `--force`. Portwho refuses root, other users’ processes, its ancestors and unknown owners. It checks the selected listeners and process start times again after confirmation. Linux needs pidfd support. macOS checks the process immediately before signaling it, leaving a small race if a PID is reused. A batch can partially complete if a process changes during signaling.

After sending the signal, Portwho waits up to about 1.5 seconds and tries binding each requested port on the supported IPv4 and IPv6 wildcard addresses. It never escalates automatically. A supervisor can restart a server, and recently closed connections can delay reuse. The same probe powers `next`. It does not reserve the port.

## Reading the results

The table shows port, PID, process name, bind address and project directory name. Use `--full` to disambiguate checkouts with identical names. Portwho walks upward from each working directory to the nearest `.git` marker, including worktree and submodule files. Outside Git it uses the nearest `package.json`, `Cargo.toml`, `go.mod`, `package.blood` or `pyproject.toml` directory. The table falls back to the working directory.

JSON contains one object per visible socket owner with numeric `port` and `pid`, plus `address`, `process`, `cwd` and `project`. On Linux the ss backend verifies each PID and file descriptor against the socket inode in procfs. Unverified owners have PID 0 in JSON and are omitted from PID mode. An empty project means the working directory had no recognized marker. An empty or dash value means metadata is unavailable. Inspecting an unused port exits 0. A cancelled stop or unconfirmed release exits 1. Invalid arguments exit 2, backend failures exit 1.

Results reflect a snapshot. Permissions and namespaces limit what the OS exposes. Processes can exit or change directories during the scan. The working directory is a clue about ownership and can differ from the actual source tree. Output contains local paths and process names, so review it before sharing.

## Verification

Run `blood check`, `blood lint`, `blood test`, build the release, then run `python3 scripts/verify.py`. The latter requires Git and Python 3, plus both `ss` and `lsof` on Linux. It opens temporary loopback listeners in separate Git worktrees, compares PID, directory and filter results against the actual processes, checks an idle socket and checks manifest fallback. The interactive checks use disposable servers in temporary project directories to exercise search, watch, cancellation, graceful and forced stops, and a listener disappearing during review.

## Timing the workflow

### Apple silicon

On macOS 27.2.1, the v0.2.0 binary took a median of 76.418 ms for one port and 76.034 ms for all listeners across 21 rounds. Plain `lsof` took 74.945 ms and 74.910 ms respectively. The benchmark measures JSON queries, including process and project lookup. It excludes interactive input and shutdown time.

On an Apple silicon Mac, replacing the second `lsof` call with `proc_pidinfo` reduced median wall time by 39% for one port and 47% for all listeners. The last column shows plain `lsof` during the updated run. Portwho also resolves the project and formats JSON.

| Query | Previous (a32c0f5) | Updated (2dbe8f1) | Plain lsof |
| --- | ---: | ---: | ---: |
| One port | 133.484 ms | 81.705 ms | 80.367 ms |
| All listeners | 148.974 ms | 78.428 ms | 77.129 ms |

These medians come from separate runs of `python3 scripts/benchmark.py` on the same Mac, with one warmup and 21 measured rounds per workload. The earlier run measured plain `lsof` at 78.716 ms and 75.020 ms respectively. The native integration checks passed for both builds. The v0.1.0 download predates this change.

### Linux lsof fallback

In a [21-round comparison](benchmarks/linux-lsof.csv) on Linux x86-64, switching from a second `lsof` call to direct directory lookup reduced median wall time from 302.110 to 157.884 ms for one port and from 358.178 to 160.299 ms for all listeners. Both builds used Blood 0.0.19 with a generic CPU target. The default Linux backend still uses `ss`. These results apply to the fallback only.

To reproduce, build revision `a32c0f5` separately and pass its binary to `python3 scripts/benchmark.py --baseline /path/to/old/portwho`. The benchmark randomizes execution order and checks the listener PID, port and project for both versions.

### Earlier measurements

On Apple silicon with macOS 27.2.1, Portwho v0.1.0 took a median of 126.2 ms for one port and 142.9 ms for all listeners. The corresponding `lsof` medians were 73.0 ms and 72.7 ms. Portwho uses `lsof` on macOS and adds project lookup and JSON formatting.

Median wall time in milliseconds on two Linux x86-64 systems. Local results include socket inode verification. The earlier CI sample predates that check. Each new CI run uploads its own timings. The Portwho command uses the `ss` backend here. It adds JSON output and project lookup to the raw listener list. The two baseline commands only identify listeners and processes.

| Query | Portwho | ss | lsof |
| --- | ---: | ---: | ---: |
| Local, one port | 115.009 | 83.512 | 152.368 |
| Local, all listeners | 116.742 | 81.142 | 156.797 |
| Earlier Ubuntu CI, one port | 7.058 | 6.471 | 3.923 |
| Earlier Ubuntu CI, all listeners | 7.099 | 6.500 | 7.778 |

[Local samples](benchmarks/linux.csv) (ss 6.1.0, lsof 4.95.0) and [Ubuntu 24.04 samples](benchmarks/ubuntu-ci.csv) from [GitHub Actions](https://github.com/iarmankhan/portwho/actions/runs/51299633177/job/158471091125) include process startup and stdout capture. Run `python3 scripts/benchmark.py > local.csv` from this checkout after building. The script starts a temporary server, checks all tools identify its PID and port and checks Portwho's project root. It discards one warmup, then runs 21 rounds with shuffled tool order. Process counts, descriptor counts and permissions affect these commands. Raw `ss` was faster than Portwho throughout. For a single port, `lsof` was fastest in CI and slowest locally. This comparison measures the commands end to end and does not isolate language performance.
