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
