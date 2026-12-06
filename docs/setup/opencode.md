# OpenCode engineering tools

`opencode.json` is project-local (verified with OpenCode 2.4.5). New work defaults to
`openai/gpt-6.2-sol` with low reasoning effort. Use `/models` to select Astra for a
difficult ABI, concurrency or debugging problem, or Sol to change an existing Astra
session. The default does not override a session's explicit choice or impose a dollar cap.

## Connect

- **Context7:** Supply `CONTEXT7_API_KEY` in the OpenCode server process environment.
  The project references that variable in a request header to `https://mcp.context7.com/mcp`.
  Keep the key out of chat and project files. To use browser sign-in instead, switch
  to the [OAuth endpoint](https://context7.com/docs/howto/oauth.md) and remove the
  API key header and `oauth: false`.
- **GitHub:** Create a [fine-grained personal access token](https://github.com/settings/personal-access-tokens/new)
  with a short expiration. Choose **Public repositories** for upstream research.
  If private access later becomes necessary, select only the required repositories
  and grant **read-only** Contents, Issues and Pull requests, plus mandatory Metadata.
  Leave all write, administration, organization and account permissions off.
  The [hosted server](https://github.com/github/github-mcp-server/blob/main/docs/server-configuration.md)
  is restricted to `repos,issues,pull_requests` with `X-MCP-Readonly: true`.

Supply `GITHUB_PERSONAL_ACCESS_TOKEN` in the environment of the **OpenCode server
process** via your secret manager. Exporting it in a terminal does not change an
already-running background service. For an isolated session, Bash can read it
without echo or shell history. For Context7, substitute `CONTEXT7_API_KEY` for
`GITHUB_PERSONAL_ACCESS_TOKEN` and change the prompt:

```bash
(
    read -rsp 'Read-only GitHub token: ' GITHUB_PERSONAL_ACCESS_TOKEN
    echo
    export GITHUB_PERSONAL_ACCESS_TOKEN
    opencode --standalone .
)
```

Use `/mcps` in that same instance to check status. For the shared service, run
`opencode mcp list` from the repository. Once connected, a small read-only check
is “Use GitHub MCP to read `README.md` in `darlinghq/darling`.” Do not paste tokens
into prompts, config files, or command arguments.

## Research and verification

`.opencode/research.md` sets the evidence and lookup rules. Each engineering skill
has its own `.opencode/skills/<id>/SKILL.md`. OpenCode advertises descriptions;
skill bodies load on demand. To inspect actual discovery for this directory:

```sh
opencode api skill.list --param "location[directory]=$PWD" |
    python3 -c 'import json,sys; print(*(s["id"] for s in json.load(sys.stdin)["data"]), sep="\n")'
```

On 2026-12-05 all nine project IDs were registered once. Context7 resolved
`/kitware/cmake` and returned upstream docs for `CMAKE_EXPORT_COMPILE_COMMANDS`.
It explicitly reported that 4.2.3 wasn't indexed; `cmake --help-variable
CMAKE_EXPORT_COMPILE_COMMANDS` confirmed the result locally. OAuth sign-in and
an authenticated GitHub lookup were pending at setup.

The GCC 15.2 dev build and smoke test passed with Ubuntu CMake 4.2.3. An independent
clean dev build with Kitware's [4.4.2 release](https://github.com/Kitware/CMake/releases/tag/v4.4.2)
also passed (1/1); the Linux x86_64 archive matched the published SHA-256
`3ada9a3f5d8a85413579bdd0ea6aa8e8da86efdd6d15c91a1afa517f2021956c`.
The current project standard is CMake 4.4.2, with a CMake 4.0 minimum
and a 4.4.2 first-party policy ceiling.

No local MCP packages are necessary. clangd already handles semantic navigation;
the built-in file/web tools cover general search. GUI automation can be evaluated
when there is a window and event loop to test.
