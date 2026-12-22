# T-Deck Pro A7682E cellular guide

The `tdeck_pro_a7682e` and `tdeck_pro_a7682e_debug` builds put **Phone**,
**Messages**, **Mail** and **Wireless** on the launcher. The PCM512A variant
has no cellular modem.

## Find your way around

Press **Space** once if the e-paper display shows a clock and unread count.
The screen saver keeps the previous page and keyboard focus. Other keys
leave the saver in place.

The launcher shows signal, carrier, time and battery above a 3 × 3 grid.
Tap **Prev** or **Next** to change pages. Tap the category at the top
right to choose **All**, **Phone**, **Outdoor** or **System**. To see all
apps again, choose **All**. **Contacts** and **Mesh chat** use radio peers.
Use **Phone** and **Messages** for telephone calls and SMS.

| Where | Touch | Keyboard |
| --- | --- | --- |
| Home or Apps | Tap an icon to open it. Tap the black title tab or **Menu** for shortcuts. | **W/S** move vertically, **A/D** move horizontally and **Enter** opens the selection. **P** opens Phone, **M** opens Messages, **$** opens the menu and **H** shows help. |
| Inside a cellular app | Tap the title tab or **Menu** for more actions. The main action is in the center of the bottom bar. | Outside text editing, **M** or **$** opens the menu. **Backspace** goes back unless the dialer has digits to erase. |
| Open menu | Select a command or tap outside to dismiss. | **W/S** moves, **Enter** selects, and **Backspace**, **M** or **$** closes the menu. Letters beside items are shortcuts. |
| Text fields | Tap the field and use the physical keyboard. | **Enter** starts or finishes editing. **Backspace** deletes a character. Ordinary text fields accept literal letters, including W, S and M. |

Choose **Menu → Settings** or press **G** while navigating an app.
**Back** returns to the page you came from.

| Starting app | Settings available here |
| --- | --- |
| Phone | Voicemail, Audio gain and Blocked numbers |
| Messages | SMS settings, including the carrier message center (SMSC) |
| Mail | Mail account, including the SMTP host and credentials |
| Wireless | Mobile settings, including APN credentials, Mobile data and Sync time |

## Set up 4G

1. With the device off, insert a SIM that supports the services you intend
   to use. Voice calls also depend on carrier support, the modem firmware
   and VoLTE provisioning where required.
2. Open **Wireless**. The first boot enables **Mobile network** by default.
   A previously saved **4G off** choice survives a firmware update and
   restart. Select **Mobile network** to switch 4G on or off independently.
3. Check the title bar. If **SIM waiting** persists, check SIM seating and
   PIN requirements. **No service** means network registration is pending.
   Check coverage and line activation. **4G** indicates registration, and
   **4G VoLTE** indicates that the modem also reported IMS registration.
   Verify voice service separately with a call.
4. **Mobile data** also defaults to on. **Voicemail** is opt-in.
   **Audio gain** cycles both speaker and microphone settings through levels 0–7.
5. Use **Wireless → Menu → Settings** for the data APN, username and
   password. Leave them blank for the operator defaults.
6. Use **Messages → Menu → Settings** for the SMS message center. Leave
   **SMSC** blank for the modem default or enter the number supplied by
   the carrier. Select **Save** after editing. An explicit SMSC applies to
   outgoing messages without rewriting the SIM's default.

### Mobile data and time

**Mobile data → On** means the modem can activate its application data
connection after registration. **Connected** means the modem reports an
active data context. Internet access and mail delivery still depend on the
operator and service. The switch applies to cellular applications such as
Mail. Wi-Fi clients retain their own connection settings.

Switching **Mobile data** off prevents the app from starting a data connection
or sending mail. It leaves the carrier's LTE and IMS connections available
for calls and SMS. Use **Mobile network** to turn off the modem itself.

The device requests time automatically after registration. Use **Wireless →
Sync time** to request another check. **Waiting** changes to **Synced** once
the clock is set or agrees with the modem. The modem's saved clock can
initialize a device with no valid time. A fresh GNSS time takes precedence.
The carrier's time-zone offset is used only if no city profile or manual
offset is saved. The launcher shows **--:--** until the clock is usable.
The clock on the launcher and screen saver updates when the displayed minute
changes, avoiding a screen refresh every second.

### Airplane mode

Open **Wireless → Airplane mode**. **Cancel** keeps the current mode.
**Restart** confirms the change and reboots the device. Both enabling and
disabling airplane mode take effect on restart, so finish calls and save
anything you need first.

Airplane mode disables the cellular modem, Wi-Fi, ESP-NOW, Bluetooth,
LoRa and the GPS/GNSS receiver. The **Mobile network** switch cannot
override it. To resume service, open **Airplane mode** again and choose
**Restart**. The saved wireless preferences apply again, including a
previous choice to leave 4G off.

## Make and receive calls

Open **Phone**. Tap the dial pad or use the following physical keys
directly, without a modifier. The same number layout works while editing
the SMS recipient or the SMSC.

| Keys | Dialed characters |
| --- | --- |
| **W E R** | 1 2 3 |
| **S D F** | 4 5 6 |
| **Z X C** | 7 8 9 |
| **A Mic Q** | `*` `0` `#` |
| **O** or a long press on the on-screen **0** | `+` |

Tap **Del** or press **Backspace** to erase one digit. Hold **Del** to
clear the number. Check the number before pressing **Enter** or tapping
**Call**. The screen changes from **Calling** to **On a call** when
connected. Use **Mute** and **Unmute** to control your microphone.
Choose **Hang up** to end the call.

An incoming call can appear over another app or wake the screen saver.
The display shows **Incoming call** and the caller ID when available.
Choose **Answer** or **Reject**. The controls briefly ignore keys held down
when the screen changes. After the call, the previous page and
focus return.

**Phone → Menu → Recents** keeps up to five entries in memory. Select an
incoming, outgoing, missed or rejected entry to fill the dialer. Check the
number, then confirm **Call** to call back. A private caller has no callback
number.

### Block or unblock a caller

Enter the number in **Phone**, open **Menu → Block number**, and confirm
**Block**. You can also select **Block** on a ringing call and confirm the
displayed number. This rejects the call and saves the number. **Phone →
Menu → Blocked** lists up to 20 saved numbers. Select a row to unblock it.

Blocking applies to incoming calls. With a nonempty list, automatic
answering waits for caller ID so a match can be rejected first. A private
caller supplies no number to match. The device treats an 11-digit Chinese
mobile number beginning with 1 and its +86 or 0086 form as the same number.
It does not match arbitrary trailing digits.

### Take a voice message when you miss a call

Open **Wireless → Voicemail** or press **V** in Wireless. Choose **Enable**
(**E**) and wait for **Preparing...** to change to **Ready**. Select
**Answer after** (**A**) to cycle
through 5, 10, 15, 20, 25, 30, 45 or 60 seconds. The default is **10 seconds**.
The device must be powered on and registered for calls. If the carrier
forwards the call first, the device cannot take a message.

1. Answer before the delay expires to speak normally. Ordinary calls have
   no recording control. Rejecting a call ends it.
2. If you leave the call unanswered, the device mutes its microphone before
   answering. A Mandarin greeting asks the caller to leave a message after
   the tone. If the greeting fails, the device ends the call without
   starting a message.
3. After the tone, the modem captures only the caller's voice for up to
   **60 seconds**. The caller can hang up earlier. At the time limit, the
   device finishes the message and ends the call. While **Taking message...**
   is visible, choose **End** to end the call early. If the modem cannot
   capture the caller's audio, it does not switch to another audio path.

Open **Phone → Menu → Voice messages** or press **T** from the dialer.
Each page shows up to five callers with local dates and times. An unknown
caller appears as **Private number**. **Time unavailable** means a valid
timestamp was missing. Use **P** or **N** to change pages. Select a message
to see its actions.

| Action | Result |
| --- | --- |
| **Play** or **Stop** (**P**) | Listen locally or stop playback. |
| **Menu → Call back** (**C**) | Fill in the caller's number when available. Check it before choosing **Call**. |
| **Menu → Delete** (**D**) | Stop playback first, check the selected message and choose **Delete** or **Cancel**. |

AMR files stay on the modem's flash. The device keeps a persistent list
of up to ten voice messages, separate from recent calls and the SD card.
Delete messages you no longer need when the list fills. Modem storage can
run out earlier. Keep the modem enabled for playback and deletion.

## Send, read and reply to SMS

**Messages** opens the inbox. Select **New** to compose or resume the draft.
Enter up to 20 digits in **To**, with an optional leading `+`. Edit **Text**
in the multiline field. Press **Enter** to finish editing, review the
recipient, and select **Send** once. The status updates as the modem responds.

| Status | What to do |
| --- | --- |
| `Preparing SMS` or `Sending SMS` | Wait for the submission result. |
| `SMS submitted` | The modem returned a message reference and a final `OK`. Confirm delivery with the recipient. |
| `SMS unconfirmed` | Confirmation was incomplete. Check with the recipient before retrying to avoid duplicates. |
| `Check number / SMS length` | Correct the recipient, shorten the text or remove unsupported characters. |
| `SMS unavailable` or a modem error | Check the SIM, network registration and message center. |

Each outgoing SMS uses one PDU segment. GSM 7-bit text fits up to 160 units.
Extension characters such as `^`, `{`, `}` and `€` each use two units.
Text outside that alphabet, including Chinese, uses UCS-2 and fits up to
70 characters in total. The modem service rejects longer messages and
characters that require a surrogate pair. Incoming multipart messages appear
as separate segments. The physical keyboard types ASCII directly. Install
the appropriate content font pack to display other scripts.

A new text shows a brief banner. Tap it to dismiss it or let it disappear.
Open **Messages** to see senders and previews. Select a row to read the full
message. Press **N** or choose **Menu → Next page** to cycle through
longer messages one page at a time.
A new arrival leaves the message you are reading in place.

**Reply** fills **To** with a numeric sender and focuses **Text**. If a
draft exists, select **Reply** again only if you want to discard that draft.
An alphanumeric sender has no reply number. The five most recent received
segments, the SMS draft and recent calls are stored in RAM. A restart
clears them.

## Mail over cellular data

Enable **Mobile data**. Open **Mail → Menu → Settings** and configure the
SMTP server, username, password, sender and optional default recipient.
**Port** cycles 465, 587 and 25.
**TLS** cycles the modem's security mode values 0–2. Use a dedicated SMTP
app password. Choose **Save**, then **Back** to compose a message.

Mail uses the modem's `CSMTPS*` commands. Availability depends on the modem
firmware and the provider's authentication and TLS policy. Check those
settings if you see **Mail unavailable** or **Email failed**. APN and mail
credentials persist in local device settings. Treat physical device access
as access to those settings.

## Verify the workflow

### Checks without placing calls or sending messages

1. Run the [modem and PDU tests](../../tests/a7682e_cellular/README.md)
   and the [keypad and screen tests](../../tests/a7682e_cellular_ui/README.md).
   They use simulated peripherals and require no SIM or carrier connection.
2. On the device, check launcher navigation, help and Space to resume.
   Open **Messages → New**, type a draft containing W and S, finish editing
   and return to the inbox. Reopen **New** and verify the draft is intact.
   Leave without selecting **Send**.
3. Open **Wireless → Airplane mode** and check **Cancel**. For a restart
   test, note the previous 4G preference first. Confirm **Restart**, verify
   **All radios off**, then disable airplane mode with another restart.
   Check that the previous 4G preference returns.

### Optional checks with a second phone

Use an agreed test number and a line authorized for the services being
tested. Confirm any applicable charges with the carrier. Leave voicemail
off for the first three checks and wait for registration.

1. Make an outgoing call. Confirm both parties hear each other. Mute and
   unmute the microphone. Hang up locally and check both phones leave the call.
2. Have the partner call while the screen saver is active. Reject the first
   call. Answer another call while editing a draft. Verify two-way audio,
   have the partner hang up and check that the draft and focus return.
   Inspect **Recent calls** and verify the callback number before dialing.
3. Send a short, unique message and compare the received text on the second
   phone. Have the partner send a reply long enough to span several lines.
   Check its sender and full text in **Messages**. Use **Reply** and confirm
   receipt on the second phone. Record submission and delivery separately.
4. With the partner's agreement, enable voicemail and let a call ring
   beyond the configured delay. Ask the partner to confirm that they hear
   the greeting and tone, then speak a short test phrase and hang up.
   Check that playback contains the phrase without local microphone audio.
   Delete the test message. Verify separately that answering before the
   delay bypasses voicemail and a blocked caller cannot leave a message.
   Restore the previous setting.

The automated tests simulate modem replies. They cannot verify audible
greetings, caller-only audio, real storage capacity or carrier behavior.
