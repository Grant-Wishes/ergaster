# Contributing to Ergaster

Report bugs and suggestions in [GitHub Issues](https://github.com/Grant-Wishes/ergaster/issues).
Include your OS, the output of `build/release/labctl system-info`, steps to reproduce,
and what you expected and observed. A small project or script helps. Remove credentials
and private project data before sharing.

## Build and test

Follow the [platform setup](README.md#build-and-run), then run these commands from the repository root.

```sh
make -j2 all
make test
```

Keep the change focused. Add a regression test for a fix and describe the tests you ran
in your pull request. See [Development](docs/DEVELOPMENT.md) for the full verification matrix.

## Sign off each commit

We use the [Developer Certificate of Origin 1.1](https://developercertificate.org/) (DCO).
Read it before contributing. If you can certify your contribution, use
`git commit -s` to add a `Signed-off-by: Your Name <you@example.org>` line to each commit.
Contributions follow the project’s [AGPL-3.0-or-later licence](LICENSE). There is no separate CLA.
