# Security Policy

## Reporting a vulnerability

Please report suspected vulnerabilities **privately**, never in a public issue:
through GitHub's
[private vulnerability reporting](https://github.com/G-Lore/lilivy-jewelry-studio/security/advisories/new),
or by email to **lorena.godoy.sartorio@gmail.com**. Include what you can: the affected component, reproduction
steps or a proof of concept, and impact as you understand it.

You will receive an acknowledgement within **7 days**. Please allow a reasonable
window for a fix before any public disclosure; you will be credited in the fix's
release notes unless you prefer otherwise.

## Supported versions

Lilivy Jewelry Studio is pre-release and ships no builds. Once it does, it will
be a rolling release with a single train and no maintenance branches: the
latest build is the supported version, older builds are not patched in place,
and the upgrade path is the fix.

## Scope notes

- **File importers parse untrusted input**: STEP, IGES, STL, OBJ and Rhino
  `.3dm` files, and the project's own document format. Crashes,
  memory-safety findings and hangs on malformed files are the highest-value
  reports — the project is written in a safe C++ subset
  ([docs/CODING_STANDARD.md](docs/CODING_STANDARD.md)) precisely to rule these
  out, so a report that defeats it matters.
- Third-party libraries (OpenCASCADE, Qt, and the others listed in the README)
  are in scope when the vulnerability is reachable through this application;
  a defect inside a library that this application cannot reach should go to
  that library's maintainers.
- The application makes no network connections and runs no plug-ins, so there
  is no remote attack surface beyond opening a file.
