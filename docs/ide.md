# Script IDE

Write an installer and design its pages. It is an app, `updraft-ide [SCRIPT.uds...]`, and a window of the [fleet console](fleet-console.md)
(**Software**, **Script IDE**; on a Mac also in the **Fleet** menu). Both are the same window (`libs/ide_ui`).

![The IDE](screenshots/ide-02-form-light.png)

The sidebar has the parts of the installer: the script ([uds-grammar.md](uds-grammar.md)), what it requires, and its custom pages. The part you pick
fills the middle; what is wrong is listed below it. **The `.uds` file is all there is**: no project file, and what you do in a form is written into the
script. **Edit as form** goes from a line of the script to its form, **Show in script** back to the line.

What you type into a form is judged with every letter, by the script's own compiler, and the problem stands at the field. It goes into the script when
you leave the field; something wrong never does, and Escape takes it back.

## The script
- **Completion** comes up as you type, or with Ctrl+Space: commands, their flags after `/`, variables after `$`, page and field types. Tab takes the
  first word, the arrow keys pick another; Return stays a new line.
- **Problems** are looked for shortly after you stop typing, for Windows, macOS and Linux at once. Click one to go there. Whether the files a script
  names exist is only seen by a build.
- Find and replace, go to line and comment out are in the menu **⋯** (on a Mac also in the menu bar): Ctrl+F, Ctrl+Alt+F, Ctrl+L, Ctrl+/. Ctrl and the
  wheel, plus or minus zoom.
- **Open** lists the last eight scripts. Each script opens in a tab with its own forms, problems, undo and build; Ctrl+N makes a new one, Ctrl+W closes
  it, Ctrl+Tab goes to the next (on a Mac ⌃Tab, the others with ⌘). A square on the tab marks unsaved changes, which are asked about before the tab or
  the window closes.

## Wizard pages
Pick a page or add one, then add fields. The page is drawn as the wizard will show it, by the wizard's own views; it is only a picture, so nothing in it
can be filled in. Pick a field there and change it at the right.

| In the picture | does |
|---|---|
| click, or Up and Down | picks a field |
| drag, or Alt+Up and Alt+Down | moves it |
| double click, or Return | goes to its properties |
| Delete | removes it |

| Field | The variable holds |
|---|---|
| Text | what was typed; **Pattern** is a regular expression it has to match |
| Checkbox | `1` or `0`; other fields below it can be shown only if it is ticked (**Shown**) |
| Folder | a path |
| Dropdown, Choice | the chosen one |

- Every change is one step for **Undo**, and touches only the lines it has to: comments and everything else stay as they are.
- A new field gets a variable (`Var`). Renaming it renames it in the whole script; removing the field removes it when nothing else uses it.
- **Edit in the script** on a field means the form can't change it safely: it goes over several lines, or comes from a macro.
- Only pages asked for with `Page custom` are designed here. The built-in ones, files, shortcuts and the registry are written in the script.

## Requirements
![The requirements](screenshots/ide-05-requirements-light.png)

The systems it runs on, memory, free disk space, runtimes and other programs, each with the least that will do. They are the script's
[`Requires`](uds-grammar.md#prerequisites) lines: setup checks them before it installs anything. An empty field isn't checked.

**Check this computer** does the same here and lists what was found. It installs nothing, but runs the commands that find the programs (`/detect`, or
`NAME --version`) and the script's own `Requires check` functions.

Lines inside an `!if` or with a `${DEFINE}` are listed below the others; the ones with a define can only be changed in the script. A package with a memory requirement needs a
setup from this version or later; an older one refuses it.

## Preview
Walks through the real wizard for this computer. **Nothing is installed**: it is a dry run on an empty made-up computer (hence the odd folder names), without `Requires` and
`Activation`, so it is not held up by a missing program and asks no licence server. A dry run starts no programs either, so a script that looks at what one
answered may end differently than for real.

## Build
Choose the folder with the files (`File "bin"` is `bin` in it; a folder `payload` beside the script is suggested), the system and where to save. The result
is an `.upkg`. The window shows how far it is, **Stop** ends it and leaves nothing behind, and a file that is there already is only replaced when you say so.

- `updraftctl run FILE.upkg --sandbox DIR` tries it without touching the system;
- drop it on the [packager](packager.md) for a signed release.

## Not verified
It has run on macOS only. The Windows installer of the console is set up to carry it, but has not been built since.
