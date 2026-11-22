import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "format.js" as Format

// The headline: how drive-sync is doing right now, and what to do about it.
Rectangle {
    id: panel

    // I: Google no longer takes the token, or the account is held for its
    // Google identity; the window opens its sign-in.
    signal signInRequested()
    readonly property bool signInOffered: backend.managed
        && (((status === "failed" || status === "fixFailed") && backend.causeKind === "signIn")
            || status === "accountHeld")

    property double now
    readonly property string status: backend.status
    readonly property var current: backend.currentRun
    readonly property bool busy: status === "running" || status === "resync" || status === "fixing"
    readonly property bool hasCurrent: !!current && current.start !== undefined
    readonly property real elapsed: hasCurrent ? Math.max(0, (now - current.start.getTime()) / 1000) : 0
    // The grouping comes from the backend, so the window, the bar and the
    // status command can never color the same state differently.
    readonly property color tone: backend.tone === "error" ? "#ff6b6b"
                                : backend.tone === "warning" ? "#ffb74d"
                                : theme.accent
    // Material Design Icons from the Nerd Font, the same glyphs the bar uses.
    readonly property string glyph: String.fromCodePoint(backend.tone === "ok" ? 0xF0160      // cloud-check
                                                       : backend.tone === "busy" ? 0xF063F    // cloud-sync
                                                       : status === "paused" ? 0xF18F6        // weather-cloudy-clock
                                                       : status === "timerOff" ? 0xF0164      // cloud-off-outline
                                                       : 0xF09E0)                             // cloud-alert

    Material.roundedScale: theme.radius
    color: "#16161a"
    radius: theme.radius
    border.width: 1
    border.color: Qt.rgba(tone.r, tone.g, tone.b, 0.45)
    implicitHeight: content.implicitHeight + 36

    function lastSuccessRun() {
        for (let i = 0; i < backend.runs.length; ++i)
            if (backend.runs[i].outcome === "success")
                return backend.runs[i]
        return null
    }

    function headline() {
        translator.language
        switch (status) {
        case "ok": return qsTr("In sync")
        case "running": return qsTr("Syncing now")
        case "resync": return qsTr("Resync in progress")
        case "paused": return qsTr("Paused")
        case "failed": return qsTr("Sync failed")
        case "interrupted": return qsTr("The last run was cut off")
        case "skipped": return qsTr("Runs are being skipped")
        case "timerOff": return qsTr("drive-sync won't run")
        case "stale": return qsTr("No sync for a while")
        case "noDrive": return qsTr("The Drive folder isn't there")
        case "noRuns": return qsTr("No sync in the log yet")
        case "conflicts": return qsTr("%n conflict copies to sort out", "", backend.conflicts.length)
        case "unavailable": return qsTr("Can't ask systemd")
        case "configError": return qsTr("DriveSync cannot read this account's config")
        case "notLoaded": return qsTr("%1 doesn't load").arg(backend.serviceUnit)
        case "accountHeld": return qsTr("Sync is held")
        case "noLog": return qsTr("No drive-sync log")
        case "fixing": return qsTr("Fixing Drive")
        case "fixWaiting": return qsTr("The fix is waiting for you")
        case "fixFailed": return qsTr("The fix stopped")
        }
        return qsTr("Reading drive-sync…")
    }

    function phaseText(phase) {
        switch (phase) {
        case "listing": return qsTr("Listing both sides")
        case "comparing": return qsTr("Comparing the two sides")
        case "applying": return qsTr("Copying changes")
        case "updating": return qsTr("Saving the new listings")
        }
        return qsTr("Working")
    }

    function causeText(kind, detail) {
        switch (kind) {
        // DriveSync fixes the drive-sync it runs; the old scripts fix their own.
        case "lostListings": return backend.managed
            ? qsTr("bisync lost its listings, the base of both sides. Use Fix… to rebuild it.")
            : qsTr("bisync lost its listings, the base of both sides. To recover: drive-sync.sh resync")
        case "outOfSync": return backend.managed
            ? qsTr("The listings of the two sides don't match, so bisync dropped its base. Use Fix… to rebuild it.")
            : qsTr("The listings of the two sides don't match, so bisync dropped its base. To recover: drive-sync.sh resync")
        case "filtersChanged": return backend.guardStopHolds
            ? qsTr("The filters changed after a run stopped at the max-delete guard, and a fix would bring those files back. Undo the filters edit first: the next run lists the deletions for you to review.")
            : qsTr("The filters changed since the last base, so every run waits. Use Fix… to rebuild the base with them.")
        case "firstSyncPending": return qsTr("The first sync was never confirmed, so nothing syncs yet. Use Fix… to see its dry run.")
        // DriveSync lists the deletions and lets one run through (D); the
        // old scripts leave it to rclone by hand.
        case "maxDelete": return backend.managed && backend.blockedCount > 0
            ? qsTr("A run would delete %Ln files, more than the guard allows, so it stopped and deleted nothing. Use Review… to see them.", "", backend.blockedCount)
            : qsTr("%1\nA fix would bring the deleted files back, so Fix… is off. Restore them, or let one run through by hand with --force.").arg(detail)
        // DriveSync signs in again through the browser; rclone's own advice
        // (rclone config reconnect) needs a terminal.
        case "signIn": return backend.managed
            ? qsTr("Google no longer accepts DriveSync's sign-in (it expired or was revoked), so nothing syncs. Use Sign in again… to fix it.")
            : qsTr("Google no longer accepts this rclone remote's sign-in (it expired or was revoked), so nothing syncs. To sign in again: rclone config reconnect, with the remote's name, in a terminal.")
        case "timeout": return qsTr("The run went past its time limit (TimeoutStartSec) and systemd stopped it.")
        case "systemd": return qsTr("systemd says the last run failed (%1), and the log has nothing about it.").arg(detail)
        case "error": return detail
        }
        return qsTr("The log has no detail about it.")
    }

    function lastSyncLine() {
        const run = lastSuccessRun()
        if (!run || !Format.valid(run.end))
            return ""
        return qsTr("Last sync at %1 (%2), took %3.")
            .arg(Format.when(run.end, now, clockFormat.timeFormat)).arg(Format.ago(run.end, now)).arg(Format.duration(run.seconds))
    }

    function nextRunLine() {
        const next = backend.nextRun
        if (!Format.valid(next))
            return ""
        const minutes = Math.ceil((next.getTime() - now) / 60000)
        if (minutes <= 0)
            return qsTr("Next run any moment now.")
        if (minutes < 60)
            return qsTr("Next run in %n min.", "", minutes)
        return qsTr("Next run at %1.").arg(Format.when(next, now, clockFormat.timeFormat))
    }

    function progressLine() {
        if (!hasCurrent)
            return ""
        let line = qsTr("%1. Started at %2, %3 so far.")
            .arg(phaseText(current.phase)).arg(Format.clock(current.start, clockFormat.timeFormat)).arg(Format.duration(elapsed))
        if (current.listed > 0)
            line += " " + qsTr("%Ln files listed.", "", current.listed)
        return line
    }

    function pauseLine() {
        const until = backend.pausedUntil
        if (!Format.valid(until))
            return qsTr("Until you resume.")
        if (until.getTime() <= now)
            return qsTr("Resumes on the next run.")
        return qsTr("Until %1.").arg(Format.when(until, now, clockFormat.timeFormat))
    }

    function lastRunLine() {
        const run = backend.runs.length ? backend.runs[0] : null
        if (!run)
            return ""
        return qsTr("Last run at %1 (%2). Log: %3")
            .arg(Format.when(run.start, now, clockFormat.timeFormat)).arg(Format.ago(run.start, now)).arg(Format.home(backend.logPath))
    }

    function fixLines() {
        const lines = []
        switch (status) {
        case "fixing":
            if (backend.fixStep === "preparing")
                lines.push(qsTr("Waiting for a run to end, then a dry run of the base."))
            else if (backend.fixStep === "base")
                lines.push(qsTr("Rebuilding the base of both sides (about 40 min). The folder stays in use."))
            else
                lines.push(qsTr("Applying your answers, then a normal run."))
            lines.push(progressLine())
            break
        case "fixWaiting":
            lines.push(backend.fixStep === "confirm"
                ? qsTr("The dry run would make %Ln copies. Use Fix… to see them and confirm.", "", backend.fixCopies)
                : qsTr("%Ln files changed in the cloud during the base run. Use Fix… to answer for each one.", "", backend.fixQuestions.length))
            break
        case "fixFailed":
            if (backend.causeKind === "signIn") {
                lines.push(qsTr("Google no longer accepts DriveSync's sign-in, so the fix stopped. Use Sign in again…, then Fix… to retry it."))
                break
            }
            lines.push(backend.causeKind !== "fixInterrupted" ? backend.causeDetail
                : backend.causeDetail === "the fix stopped halfway" ? qsTr("It stopped halfway: a logout, a shutdown or a kill.")
                : qsTr("%1 ended with %2. See: journalctl --user -u %1").arg(backend.fixUnit).arg(backend.causeDetail),
                qsTr("Use Fix… to retry or cancel it."))
            break
        }
        lines.push(qsTr("Runs wait until the fix ends."))
        return lines
    }

    function details() {
        translator.language
        const lines = []
        switch (status) {
        case "ok":
        case "conflicts":
        case "stale":
            lines.push(lastSyncLine(), nextRunLine())
            break
        case "running":
            lines.push(progressLine())
            break
        case "paused":
            lines.push(pauseLine(), lastSyncLine())
            break
        case "resync":
            lines.push(qsTr("drive-sync.sh resync stopped the timer on purpose; it comes back on when the resync ends."),
                       progressLine())
            break
        case "failed":
            lines.push(causeText(backend.causeKind, backend.causeDetail), lastRunLine())
            break
        case "interrupted":
            lines.push(qsTr("rclone stopped without an end line (killed, shut down or crashed). The next run recovers with --recover."),
                       lastRunLine(), nextRunLine())
            break
        case "skipped":
            if (backend.causeKind === "oldDriveSync")
                lines.push(qsTr("An old drive-sync (%1) syncs this folder too, so DriveSync holds its runs. Remove it by hand.")
                           .arg(backend.causeDetail))
            else
                lines.push(qsTr("systemd skips every run because /home isn't the Crucial one (emergency home?)."))
            break
        case "timerOff":
            lines.push(qsTr("No run happens until the timer is back on: systemctl --user enable --now %1").arg(backend.timerUnit),
                       lastSyncLine())
            break
        case "noDrive":
            lines.push(qsTr("Expected at %1.").arg(Format.home(backend.drivePath)))
            break
        case "noRuns":
            lines.push(qsTr("The log has no run yet, so nothing says the two sides match."), nextRunLine())
            break
        case "unavailable":
            lines.push(qsTr("systemctl didn't answer, so the state below comes from the log alone."))
            break
        case "configError":
            // The loader's own reason: which file, and what is wrong in it.
            lines.push(backend.causeDetail)
            break
        case "notLoaded":
            lines.push(qsTr("LoadState is %1. See: systemctl --user status %2").arg(backend.causeDetail).arg(backend.serviceUnit))
            break
        case "accountHeld":
            // Until 5.5 signing in again is the one way out: no text names
            // a disconnect, which does not exist yet.
            lines.push(backend.causeKind === "otherAccount"
                ? qsTr("The last sign-in returned another Google account than the one this folder syncs with, so nothing syncs. Use Sign in again… with the right account.")
                : qsTr("DriveSync could not check which Google account the last sign-in returned, so nothing syncs until it can: %1. It checks again every hour; Sign in again… checks it now.").arg(backend.causeDetail),
                lastSyncLine())
            break
        case "noLog":
            lines.push(qsTr("Expected at %1.").arg(Format.home(backend.logPath)))
            break
        case "fixing":
        case "fixWaiting":
        case "fixFailed":
            lines.push(...fixLines())
            break
        }
        return lines.filter(line => line !== "").join("\n")
    }

    // What the resolver says about the set of accounts, one line each.
    function noticeLines() {
        translator.language
        return backend.notices.map(notice => {
            switch (notice.kind) {
            case "staleConfig":
                return qsTr("%1 is ignored: DriveSync keeps each account's config under accounts/. Remove it by hand.")
                    .arg(Format.home(notice.path))
            case "moveStuck":
                return qsTr("DriveSync's move to accounts stopped halfway, so nothing syncs. Clear what stuckReason in %1 names, then run: drive-sync accounts --migrate")
                    .arg(Format.home(notice.path))
            }
            return ""
        }).filter(line => line !== "").join("\n")
    }

    function warningText(code) {
        translator.language
        switch (code) {
        case "timerOff": return qsTr("Timer is off")
        case "timerDisabled": return qsTr("Timer won't start on boot")
        case "conflicts": return qsTr("%n conflict copies", "", backend.conflicts.length)
        case "oldDriveSync": return qsTr("Old drive-sync found")
        }
        return code
    }

    ColumnLayout {
        id: content
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 18 }
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Text {
                text: panel.glyph
                textFormat: Text.PlainText
                font.family: "JetBrainsMono Nerd Font"
                font.pixelSize: 30
                color: panel.tone
                SequentialAnimation on opacity {
                    running: panel.busy
                    loops: Animation.Infinite
                    onRunningChanged: if (!running) parent.opacity = 1
                    NumberAnimation { to: 0.25; duration: 700; easing.type: Easing.InOutQuad }
                    NumberAnimation { to: 1; duration: 700; easing.type: Easing.InOutQuad }
                }
            }

            Label {
                Layout.fillWidth: true
                text: panel.headline()
                font.pixelSize: 24
                font.weight: Font.DemiBold
                color: "#f4f4f5"
                elide: Text.ElideRight
            }
        }

        Label {
            Layout.fillWidth: true
            text: panel.details()
            visible: text !== ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            lineHeight: 1.25
            color: "#c4c4cc"
            font.pixelSize: 14
        }

        Label {
            Layout.fillWidth: true
            text: panel.noticeLines()
            visible: text !== ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            lineHeight: 1.25
            color: "#ffcc80"
            font.pixelSize: 14
        }

        RowLayout {
            visible: panel.signInOffered
            spacing: 8
            Button {
                text: qsTr("Sign in again…")
                focusPolicy: Qt.NoFocus
                // Drawn by hand, like the banners' buttons.
                background: Rectangle {
                    implicitHeight: 34
                    radius: Math.min(4, theme.radius)
                    color: parent.down ? Qt.darker(theme.accent, 1.2) : theme.accent
                }
                contentItem: Label {
                    text: parent.text
                    textFormat: Text.PlainText
                    color: "#101010"
                    font.weight: Font.DemiBold
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: "I"
                onClicked: panel.signInRequested()
            }
        }

        ProgressBar {
            Layout.fillWidth: true
            visible: panel.busy
            indeterminate: !panel.hasCurrent || current.resync || backend.typicalSeconds <= 0
                           || panel.elapsed > backend.typicalSeconds
            value: backend.typicalSeconds > 0 ? Math.min(1, panel.elapsed / backend.typicalSeconds) : 0
        }

        Flow {
            Layout.fillWidth: true
            spacing: 8
            visible: backend.warnings.length > 0

            Repeater {
                model: backend.warnings
                delegate: Rectangle {
                    required property string modelData
                    radius: Math.min(4, theme.radius)
                    color: "#2a2216"
                    border.color: "#6b5023"
                    implicitWidth: chip.implicitWidth + 16
                    implicitHeight: chip.implicitHeight + 8
                    Label {
                        id: chip
                        anchors.centerIn: parent
                        text: panel.warningText(parent.modelData)
                        color: "#ffcc80"
                        font.pixelSize: 13
                    }
                }
            }
        }
    }
}
