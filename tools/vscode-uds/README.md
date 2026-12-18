# UDS for VS Code

Highlighting and diagnostics for Updraft installer scripts (`.uds`).

- **Highlighting** comes from `syntaxes/uds.tmLanguage.json`, generated from the compiler's op table:
  `updraftctl grammar --vscode -o syntaxes/uds.tmLanguage.json`. A test fails when the checked-in file is out of date.
- **Diagnostics**: on open and save, the extension runs `updraftctl lint --json FILE` (all three platforms) and shows the
  errors and warnings. Settings: `uds.updraftctlPath`, `uds.lintOnSave`, `uds.payloadDir`.

Install from this folder: `code --install-extension .` does not take folders, so package it first with
`npx @vscode/vsce package` and install the `.vsix`, or open the folder in VS Code and press F5 to try it.
