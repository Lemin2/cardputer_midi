---
name: esp-idf-build
description: "Build ESP-IDF projects by reading .vscode settings, detecting the current IDF version, sourcing the matching Espressif PowerShell profile, then running idf.py build/flash/monitor/clean commands. Use for compile/build/flash/monitor ESP32 firmware and ESP-IDF troubleshooting."
argument-hint: "[build|flash|monitor|clean|fullclean|set-target <chip>|menuconfig]"
---

# ESP-IDF Build Skill

Use this skill to build ESP-IDF projects in a reproducible way using **project-local VS Code ESP-IDF config**.

## When to Use

- Build/compile an ESP-IDF firmware project
- Flash firmware to device and open monitor
- Run clean/fullclean and rebuild
- Change target chip (`esp32s3`, `esp32c3`, etc.)
- Investigate ESP-IDF compile/link errors

## Required Config Discovery (Do First)

1. Read `${workspaceFolder}/.vscode/settings.json`.
2. Resolve ESP-IDF root from these keys in order:
   - `idf.currentSetup` (preferred)
   - `idf.espIdfPathWin`
   - `idf.espIdfPath`
3. Resolve serial port from:
   - `idf.portWin` (Windows)
   - fallback: `idf.port`
4. Resolve target from:
   - `idf.customExtraVars.IDF_TARGET` (if present)
5. Detect IDF version from `idf.currentSetup` path (e.g. `C:\\esp\\v6.0.1\\esp-idf` -> `v6.0.1`).

## Command Execution Strategy (Windows)

1. Build profile script path from detected version:
   - `C:\\Espressif\\tools\\Microsoft.<idf-version>.PowerShell_profile.ps1`
   - Example: `C:\\Espressif\\tools\\Microsoft.v6.0.1.PowerShell_profile.ps1`
2. If profile exists, initialize environment first:
   - `& 'C:\\Espressif\\tools\\Microsoft.v6.0.1.PowerShell_profile.ps1'`
3. Run action command directly with `idf.py` in the same PowerShell invocation:
   - `idf.py build`
   - `idf.py -p <PORT> flash monitor`
4. If profile script is missing, fallback to explicit path execution:
   - `<idf_path>\\tools\\idf.py <action args>` via resolved python
5. If python env is still missing, report actionable fix:
   - `python <idf_path>\\tools\\idf_tools.py install-python-env`
   - then re-run the same action.

## Standard Actions

- Build: `build`
- Flash: `-p <PORT> flash`
- Monitor: `-p <PORT> monitor`
- Flash + monitor: `-p <PORT> flash monitor`
- Clean: `clean`
- Full clean: `fullclean`
- Set target: `set-target <chip>`
- Configure: `menuconfig`

## Build Troubleshooting Checklist

- `.vscode/settings.json` missing or malformed
- `idf.currentSetup` path invalid
- `Microsoft.<idf-version>.PowerShell_profile.ps1` not found under `C:\\Espressif\\tools\\`
- `<idf_path>\\tools\\idf.py` not found
- Python env missing for selected ESP-IDF
- Target mismatch between `sdkconfig` and board target
- Missing component in `idf_component_register(... PRIV_REQUIRES ...)`
- Conflicting symbols from duplicate callbacks/functions
- Stale build directory requiring `fullclean`

## Output Expectations

- Show resolved `idf_path`, detected `<idf-version>`, profile script path, and executed command
- Keep output concise
- On failure, show first actionable error + next fix command
