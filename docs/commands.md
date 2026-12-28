# Commands

| Command | Effect |
| --- | --- |
| `brimc reload` | Read the configuration again |
| `brimc stats` | Memory, CPU cycles, redraws and more |
| `brimc set <name> <text>` | Change a `text` widget |
| `brimc panel <name>` | Open a panel, or close it |
| `brimc focus` | Use the bar [with the keyboard](accessibility.md), or stop that |
| `brimc startup [on\|off]` | Start Brim when you sign in, or say whether it does: `on`, `off`, or `blocked` if you turned it off in Windows' settings |
| `brimc theme [name]` | Try a [theme](themes.md) until `brimc reload`, or list them all |
| `brimc subscribe` | Print changes and clicks until the bar closes |
| `brimc check` | Read the configuration, its modules and its theme, for both the light and the dark mode of Windows, and report mistakes without changing the bar |
| `brimc log` | The latest mistakes, and what [modules](modules.md#finding-mistakes) wrote |
| `brimc quit` | Close the bar |

Each one prints a line of JSON and exits with 0 if it worked, so scripts can use it: `(brimc stats | ConvertFrom-Json).private_kb`. `reload` and `check` add a `warning` if the file has unknown settings or a font that neither Windows nor Brim has. `brim msg <command>` does the same, but shells don't wait for it because Brim is a windowed program.

Programs can also use the pipe `\\.\pipe\brim-<session id>` directly: send one command in UTF-8 and a line break, then read one line, or all that follow after `subscribe`. Only your own user account can connect.
