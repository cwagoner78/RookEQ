# Support

Rook EQ 1.4.0 is free for Windows, 64-bit VST3.

Download the signed installer from [GitHub](https://github.com/cwagoner78/RookEQ/releases/download/v1.4.0/RookEQ-1.4.0-win64.exe) or [Gumroad](https://cwagoner78.gumroad.com/l/rook-eq). To verify the publisher, open the installer’s **Properties > Digital Signatures**, select **Clint Wagoner** and choose **Details**.

Contact [Clint Wagoner](https://clintwagoner.com/). Support and fixes are offered as time allows.

## Update checks

Choose **Settings → Check for updates** to look up the latest stable release on GitHub. **Check for updates weekly** is off by default. If you enable it, Rook EQ checks when the editor is open and a week has passed since the last attempt. It skips automatic checks during offline rendering.

GitHub receives your IP address and a generic Rook EQ client name. Rook EQ compares versions locally. The request contains no installed version, account ID, audio, project data or diagnostics. Turning off weekly checks clears the saved attempt time and release version.

When a newer release is available, click **Update available** above Settings to open GitHub in your browser. Download the installer, save your project and close your DAW before installing.

## Send a private problem report

**Built from source?** The default build has no reporting service or upload page configured. Choose **Save ZIP** to keep a local copy. Review its contents before sharing it privately.

In the distributed plugin, choose **Settings → Report a problem**. Describe what happened, what you expected, and how to reproduce it. You can attach a PNG screenshot. The plugin sends your description, screenshot, build/host information, audio settings, and diagnostic excerpts from the current and most recent previous session in the same host. No audio or DAW projects are collected. Review your text and screenshot for private information before sending.

A successful submission displays an **RQ-…** receipt. Failed reports remain available for retry. Nothing uploads until you choose Send or Retry. There is no manual log upload step. The plugin rotates and cleans up local logs while it runs. Uploaded reports remain in private storage without automatic expiry. Reporting is subject to service availability and capacity limits. Read the included PRIVACY.txt before sending.

## Report a bug

Use the in-plugin form to send diagnostics privately. If you want to discuss an issue publicly, [open a bug report](https://github.com/cwagoner78/RookEQ/issues/new?template=bug_report.yml) and include the following details.

- Rook EQ version or build date.
- DAW name and version, and Windows version.
- Sample rate, buffer size, and whether the track is mono or stereo.
- Steps to reproduce the problem, what you expected, and what happened.
- A screenshot or short recording, if useful.

For an interface problem, include display scaling and the number of open plugin windows. For a dynamics problem, note whether you used an external sidechain.

GitHub issues are public. Remove personal information from attachments and share only audio you have permission to publish.

Do not attach diagnostic log ZIPs to a public GitHub issue. Use the in-plugin form for private diagnostics.

## Suggest a feature

[Open a feature request](https://github.com/cwagoner78/RookEQ/issues/new?template=feature_request.yml). Describe the mixing task you want to accomplish and how the proposed change would help.

[Back to Rook EQ](README.md)
