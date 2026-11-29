# Zai Chat for Nokia N900

![Zai Chat logo](app/zai-chat.png)

Zai Chat is a native Maemo 5 client for Z.AI Coding Plan and **GLM-5.3-Flash**.
It uses Qt 4.7 and fits the N900's 800 × 480 screen.

![Zai Chat displaying a sample conversation in the Maemo SDK](docs/zai-chat-preview.png)

## Using the app

Open **Zai Chat** from the Maemo application menu and enter your Z.AI Coding
Plan API key when prompted. The app saves the key in your local profile.
To replace it, open **Menu → API key**.

- Start a **New chat** or open an existing conversation from the list.
- Tap **Send** or press **Ctrl+Enter**. Replies appear as they arrive. Tap
  **Cancel** to stop a request and keep the draft.
- Press **Esc** to switch between the editor and the conversation.
- Use **Menu** to change the theme, reading font, answer length, or input
  language. English and Russian input use the languages enabled in Maemo's
  **Text input** settings.
- Use **Export TXT** to save completed turns as a text file. History,
  drafts, and settings live in `~/.n900-chat/`.

## Build a package

Use a running Maemo 5 Fremantle SDK with Qt 4.7 and the `FREMANTLE_ARMEL`
and `FREMANTLE_X86` Scratchbox targets. The host needs Bash, OpenSSH,
`tar`, and `base64`. The build scripts connect to the SDK VM as `maemo`
and default to `127.0.0.1:2222`, the forwarded address used by the SDK's UTM setup.
Set `MAEMO_SDK_HOST` and `MAEMO_SDK_PORT` for other addresses.

Reuse an existing SDK SSH key by setting `MAEMO_SDK_SSH_KEY` to its absolute
path. To set up a local key instead, run the following command from the
repository root and enter the SDK account password when prompted.

```sh
./scripts/setup-ssh.sh sdk
```

Build the ARMEL package for the phone or the i386 package for the SDK.
Run the builds one at a time because Scratchbox uses a single active target.
Both packages appear in `dist/`.

```sh
./scripts/build-chat.sh
./scripts/build-chat.sh FREMANTLE_X86
```

For an SDK preview, log in to the VM's Ubuntu desktop, build the i386
package, and run `./scripts/preview-chat.sh`. Close the app normally to
save the draft. Run `./scripts/stop-preview.sh` before switching from
the preview to an ARMEL build.

The build copies a PEM CA bundle from the host into each package. Set
`N900_CA_BUNDLE` to use a particular bundle. The legacy OpenSSL runtime
comes from the two ARMEL packages in `vendor/`, which also contains their
copyright notice. The i386 preview runs that runtime through Scratchbox's
ARM emulator.

## Install on an N900

Download the ARMEL package from [GitHub Releases](https://github.com/alexex1993/n900-zai-chat/releases)
or build it from source. If you installed an earlier build, remove it in
Maemo Application Manager first. The current package ID is `zai-chat`
and the app reads your conversations and settings from `~/.n900-chat/`.

To install over SSH, place a downloaded package in `dist/` and make sure
OpenSSH is running on the phone.
Use its Wi-Fi address in place of the example below. The setup command
registers an SSH key for the phone's root account. Set
`N900_DEVICE_SSH_KEY` to reuse an existing authorized key instead.

```sh
export N900_HOST=192.168.1.50
./scripts/setup-ssh.sh device
./scripts/install-chat.sh
```

You can also copy the ARMEL package to the phone and install it as root
with `dpkg -i`.

## Run the SDK tests

After building `FREMANTLE_X86`, connect with `./scripts/ssh.sh` and enter
Scratchbox with `/scratchbox/login`. Run the tests in a temporary directory
to give them a separate profile.

```sh
work=$(mktemp -d)
cd "$work"
qmake /home/maemo/projects/n900-zai-chat/zai-chat/tests.pro
make
mkdir home
HOME="$work/home" ./chat-tests
```

The tests cover streaming response framing, JSON and Unicode handling,
conversation persistence, and TXT export.
