# Git workflow

- Use the existing `ui` branch for every UI task, including supporting bridge, backend, test, and documentation changes needed by that task.
- Commit and push UI work directly to `ui`. Reuse this branch; do not create a separate branch for each UI change.
- Do not open a pull request or merge UI work into `main` unless the user explicitly requests it.
