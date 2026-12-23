# Portwho

Find the local process and project behind a listening TCP port. Written in [Blood](https://blood-lang.org/).

```sh
blood build --release -o portwho
./portwho 3000
./portwho --json
./portwho --lsof 8080
```

Build with Blood 0.0.19. Linux uses iproute2's `ss` with `/proc` and falls back to `lsof`. macOS uses the system `lsof`. The `--lsof` option selects that backend explicitly. No root privileges are required. No process receives a signal.

## Reading the results

The table shows port, PID, process name, bind address and project path. For example, two copies of a dev server can have the same executable name while one runs in the main Git checkout and the other runs in a linked worktree. Portwho walks upward from each working directory to the nearest `.git` marker, including worktree and submodule files. Outside Git it uses the nearest `package.json`, `Cargo.toml`, `go.mod`, `package.blood` or `pyproject.toml` directory. The table falls back to the working directory.

JSON contains one object per visible socket owner with numeric `port` and `pid`, plus `address`, `process`, `cwd` and `project`. Missing owners have PID 0. An empty project means the working directory had no recognized marker. An empty or dash value means metadata is unavailable. An unused port produces an empty array and exit status 0. Invalid arguments exit 2, backend failures exit 1.

Results reflect a snapshot. Permissions and namespaces limit what the OS exposes. Processes can exit or change directories during the scan. The working directory is a clue about ownership and can differ from the actual source tree. Output contains local paths and process names, so review it before sharing.

## Verification

Run `blood check`, `blood lint`, `blood test`, build the release, then run `python3 scripts/verify.py`. The latter requires Git and Python 3, plus both `ss` and `lsof` on Linux. It opens temporary loopback listeners in separate Git worktrees, compares PID, directory and filter results against the actual processes, checks an idle socket and checks manifest fallback. The temporary servers exit when the test closes their stdin.

## Timing the workflow

Median wall time in milliseconds on two Linux x86-64 systems. The Portwho command uses the `ss` backend here. It adds JSON output and project lookup to the raw listener list. The two baseline commands only identify listeners and processes.

| Query | Portwho | ss | lsof |
| --- | ---: | ---: | ---: |
| Local, one port | 94.882 | 94.747 | 174.611 |
| Local, all listeners | 91.030 | 84.921 | 166.859 |
| Ubuntu CI, one port | 7.058 | 6.471 | 3.923 |
| Ubuntu CI, all listeners | 7.099 | 6.500 | 7.778 |

[Local samples](benchmarks/linux.csv) (ss 6.1.0, lsof 4.95.0) and [Ubuntu 24.04 samples](benchmarks/ubuntu-ci.csv) from [GitHub Actions](https://github.com/iarmankhan/portwho/actions/runs/51299633177/job/158471091125) include process startup and stdout capture. Run `python3 scripts/benchmark.py > local.csv` from this checkout after building. The script starts a temporary server, checks all tools identify its PID and port and checks Portwho's project root. It discards one warmup, then runs 21 rounds with shuffled tool order. Process counts, descriptor counts and permissions affect these commands. Raw `ss` was faster than Portwho throughout. For a single port, `lsof` was fastest in CI and slowest locally. This comparison measures the commands end to end and does not isolate language performance.
