# Contributing

This page says how to send a change as a pull request. Problems and new HmiMain builds go in an issue: the
[FAQ](FAQ.md#what-do-i-put-in-an-issue) says what to put in it.

## Sending a change

- **Send fixes as a pull request.** Search the open pull requests first, and before a larger feature ask in an issue:
  the maintainer may already have the same change, released or on its way.
- **Base your branch on `milestone` and open the pull request against it.**
- **Leave out unrelated commits and files.**
- **Leave `aa/` as it is.** It stays unchanged until this repository is merged back into
  [josemalm32/bmw-cic-androidauto](https://github.com/josemalm32/bmw-cic-androidauto). Send Android Auto changes
  there.
- **Say why a new setting is needed.** Settings that people rarely change belong in the install menu or in `CPLSET/`
  on the stick rather than in the plugin on the CIC.
- **Keep the flash small.** `CPPlugin.so` lives in the CIC's NOR flash, which has little room. Put code and texts in
  `libcicplay.so` on the HDD where you can.
- **Use the CIC's own UI components**, listed in
  [cic-plugin-framework](https://github.com/josemalm32/cic-plugin-framework/blob/main/docs/research/cic-components.md).

### Title and description

Pull requests are squash merged. Most titles follow `<area>: <what changes>` in a plain sentence, for example
`cpl: get the sound back when the CIC is woken right after going to sleep`.

In the description, say:

- what changes and why, with a link to the issue if there is one;
- what you tested and where: the car, the HmiMain build, the phone and OS version, wired or wireless (which
  adapter), and the release or commit it is based on. If it was not tested in a car, say so.

## Building

[cpl/README.md](cpl/README.md#getting-the-sources) says how to get the sources (with their submodules) and build the
stick. Releases, named by date (for example 2026.12.16), are made by the maintainer.
