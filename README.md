# ChatGPT Tools

Geometry Dash / Geode mod prototype. Target: Geometry Dash 2.2091, Geode 6.0.0, Windows x64.

## Build locally

Install the Geode CLI and SDK, then run `geode build` from this folder.

## Build on GitHub Actions

This repository includes `.github/workflows/build.yml`. Push the project to a GitHub repository on `main` or `master`, or manually run the workflow from the Actions tab. The workflow builds for Win64 and uploads the `.geode` output as an artifact named `ChatGPT-Tools-Windows-x64`.

## Current status

This is an early prototype, not yet validated in-game. The macro implementation and UI still need compilation fixes and runtime testing. Do not treat the first successful compile as proof that macro playback is deterministic or that all controls work correctly.
