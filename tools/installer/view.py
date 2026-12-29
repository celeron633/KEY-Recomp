# SPDX-License-Identifier: GPL-3.0-only
"""Setup widgets and the state that must survive a language change."""

from collections import deque

from PyQt6.QtCore import Qt, QTimer
from PyQt6.QtWidgets import (QApplication, QDialog, QHBoxLayout, QLabel, QLineEdit, QPlainTextEdit,
                             QPushButton, QSizePolicy, QTextEdit, QVBoxLayout, QWidget)

from pipeline import build
import setup_messages as msg
from theme import Banner, Card, FabricButton, FabricCheckBox, Linen, StepLabel, STYLE, YarnProgressBar, YarnScrollBar


class MessageDialog(QDialog):
    def __init__(self, parent, title, message, confirm=None):
        super().__init__(parent)
        self.setWindowTitle(parent.windowTitle())
        outer = QVBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        linen = Linen()
        outer.addWidget(linen)
        layout = QVBoxLayout(linen)
        layout.setContentsMargins(14, 14, 14, 14)
        layout.setSpacing(12)
        card = Card()
        card.heading.setText(parent.text(title))
        card.heading.setIndent(34)
        layout.addWidget(card)

        # Keep long paths selectable and wrap even when there are no spaces.
        body = QTextEdit(readOnly=True)
        card.body.addWidget(body)
        body.setStyleSheet("QTextEdit { background: transparent; border: none; }")
        body.setVerticalScrollBar(YarnScrollBar())
        body.ensurePolished()
        body.setPlainText(parent.text(message))
        body.setFixedWidth(420)
        body.document().setDocumentMargin(0)
        body.document().setTextWidth(body.width())
        body.setFixedHeight(min(260, int(body.document().size().height()) + 2))

        buttons = QHBoxLayout()
        buttons.addStretch()
        accept = FabricButton(parent.text(confirm or msg.OK), primary=True)
        accept.setFixedSize(112, 46)
        accept.danger = confirm == msg.DELETE
        accept.clicked.connect(self.accept)
        if confirm:
            cancel = FabricButton(parent.text(msg.CANCEL))
            cancel.setFixedSize(accept.size())
            cancel.clicked.connect(self.reject)
            buttons.addWidget(cancel)
        buttons.addWidget(accept)
        layout.addLayout(buttons)
        default = cancel if confirm else accept
        default.setDefault(True)
        default.setFocus()
        self.setFixedSize(self.sizeHint())


class SetupView(Linen):
    def __init__(self):
        super().__init__()
        self.setMinimumWidth(800)
        self.setStyleSheet(STYLE)
        self.labels = []
        self.entries = deque(maxlen=3000)
        self.active = 0
        self.current_status = msg.READY
        self.current_action = msg.INSTALL

        # Center the form at its natural height. Only the open log takes surplus height.
        outer = QHBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        outer.setSpacing(0)
        self.content = QWidget()
        self.content.setMaximumWidth(1080)
        self.content.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Maximum)
        outer.addStretch()
        outer.addWidget(self.content, 1)
        outer.addStretch()

        layout = QVBoxLayout(self.content)
        layout.setContentsMargins(22, 20, 22, 18)
        layout.setSpacing(14)
        banner = Banner()
        self.language = banner.language
        self.labels.append((banner.subtitle, msg.SUBTITLE))
        layout.addWidget(banner)

        columns = QHBoxLayout()
        columns.setSpacing(14)
        layout.addLayout(columns)
        self.inputs = QWidget()
        fields = QVBoxLayout(self.inputs)
        fields.setContentsMargins(0, 0, 0, 0)
        fields.setSpacing(10)
        self.image, self.browse_image = self.path_field(fields, msg.DISC_IMAGE, "#e5ba67", msg.DISC_HINT)
        self.auto_clean = FabricCheckBox()
        self.auto_clean.setChecked(True)
        self.desktop_shortcut = FabricCheckBox()
        self.desktop_shortcut.setChecked(True)
        self.labels.extend([(self.auto_clean, msg.AUTO_CLEAN), (self.desktop_shortcut, msg.DESKTOP_SHORTCUT)])
        self.out, self.browse_folder = self.path_field(fields, msg.INSTALL_FOLDER, "#80b2c9", msg.FOLDER_HINT,
                                                       self.auto_clean, self.desktop_shortcut)
        columns.addWidget(self.inputs, 5)
        columns.addWidget(self.progress_card(), 3)

        self.log_panel = self.make_log_panel()
        self.log_panel.hide()
        layout.addWidget(self.log_panel, 1)
        self.log_growth = 0
        row = QHBoxLayout()
        footer = QLabel(objectName="hint")
        footer.setWordWrap(True)
        self.labels.append((footer, msg.FOOTER))
        row.addWidget(footer, 1)
        self.open = FabricButton("")
        self.labels.append((self.open, msg.OPEN_FOLDER))
        self.open.hide()
        row.addWidget(self.open)
        self.action = FabricButton("", primary=True)
        self.action.setMinimumWidth(144)
        row.addWidget(self.action)
        layout.addLayout(row)

        self.language.currentChanged.connect(self.refresh_language)
        self.refresh_language()
        self.resize(844, self.sizeHint().height())

    def path_field(self, layout, title, color, hint, *options):
        card = Card(color)
        row = QHBoxLayout()
        edit = QLineEdit()
        button = FabricButton("")
        row.addWidget(edit)
        row.addWidget(button)
        card.body.addLayout(row)
        note = QLabel(objectName="hint")
        note.setWordWrap(True)
        card.body.addWidget(note)
        if options:
            choices = QHBoxLayout()
            for option in options:
                choices.addWidget(option)
            card.body.addLayout(choices)
        self.labels.extend([(card.heading, title), (button, msg.BROWSE), (note, hint)])
        card.body.addStretch()
        layout.addWidget(card)
        return edit, button

    def progress_card(self):
        card = Card("#97bf89")
        self.labels.append((card.heading, msg.PROGRESS))
        self.status = QLabel(objectName="stage")
        self.status.setWordWrap(True)
        self.status.setTextFormat(Qt.TextFormat.PlainText)
        card.body.addWidget(self.status)
        self.bar = YarnProgressBar()
        self.bar.setFixedHeight(10)
        self.bar.setTextVisible(False)
        self.bar.setValue(0)
        card.body.addWidget(self.bar)
        card.body.addSpacing(4)
        steps = QVBoxLayout()
        steps.setSpacing(0)
        self.steps = [StepLabel(i, len(msg.STEPS)) for i in range(1, len(msg.STEPS) + 1)]
        for step in self.steps:
            steps.addWidget(step)
        card.body.addLayout(steps)
        card.body.addStretch()
        self.detail = QPushButton(objectName="detail")
        self.clean = QPushButton(objectName="detail")
        self.labels.append((self.clean, msg.CLEAN))
        links = QHBoxLayout()
        for button in (self.detail, self.clean):
            button.setCursor(Qt.CursorShape.PointingHandCursor)
            links.addWidget(button)
        links.insertStretch(1)
        self.detail.clicked.connect(self.toggle_log)
        card.body.addLayout(links)
        return card

    def make_log_panel(self):
        panel = QWidget()
        layout = QVBoxLayout(panel)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(6)
        header = QHBoxLayout()
        title = QLabel(objectName="field")
        self.labels.append((title, msg.LOG_TITLE))
        header.addWidget(title)
        header.addStretch()
        self.copy_button = FabricButton("")
        self.copy_button.setFixedHeight(36)
        self.copy_button.setEnabled(False)
        self.copy_button.clicked.connect(self.copy_log)
        header.addWidget(self.copy_button)
        layout.addLayout(header)
        self.log = QPlainTextEdit(readOnly=True)
        self.log.setVerticalScrollBar(YarnScrollBar())
        self.log.setMaximumBlockCount(self.entries.maxlen)
        self.log.setMinimumHeight(76)
        self.log.textChanged.connect(self.log_changed)
        layout.addWidget(self.log, 1)
        self.copy_timer = QTimer(self)
        self.copy_timer.setSingleShot(True)
        self.copy_timer.timeout.connect(self.update_log_buttons)
        return panel

    def log_changed(self):
        empty = self.log.document().isEmpty()
        self.copy_button.setEnabled(not empty)
        if empty:
            self.copy_timer.stop()
            self.update_log_buttons()

    def copy_log(self):
        QApplication.clipboard().setText(self.log.toPlainText())
        self.copy_timer.start(1500)
        self.update_log_buttons()

    def text(self, message):
        return message[self.language.currentIndex()] if isinstance(message, msg.Message) else message

    def show_message(self, title, message, confirm=None):
        dialog = MessageDialog(self, title, message, confirm)
        result = dialog.exec()
        dialog.deleteLater()
        return result == QDialog.DialogCode.Accepted

    def refresh_language(self):
        self.setWindowTitle(self.text(msg.TITLE))
        self.language.setAccessibleName(self.text(msg.LANGUAGE))
        for widget, message in self.labels:
            widget.setText(self.text(message))
        self.image.setPlaceholderText(self.text(msg.IMAGE_PLACEHOLDER.format(formats=build.IMAGE_FORMATS)))
        self.show_step(self.active)
        self.set_action(self.current_action)
        self.set_status(self.current_status)
        self.update_log_buttons()
        scroll = self.log.verticalScrollBar()
        position = scroll.value() if scroll.value() < scroll.maximum() else None
        self.log.setPlainText("\n".join(self.text(entry) for entry in self.entries))
        scroll.setValue(scroll.maximum() if position is None else position)

    def set_status(self, message):
        # Queued progress can arrive after the Stop click.
        if self.current_action == msg.STOPPING:
            message = msg.STOPPING
        self.current_status = message
        self.status.setText(self.text(message))

    def set_action(self, message):
        self.current_action = message
        self.action.danger = message == msg.STOP
        self.action.setText(self.text(message))

    def update_log_buttons(self):
        self.detail.setText(self.text(msg.SHOW_LOG if self.log_panel.isHidden() else msg.HIDE_LOG))
        self.copy_button.setText(self.text(msg.COPIED if self.copy_timer.isActive() else msg.COPY_LOG))

    def toggle_log(self):
        opening = self.log_panel.isHidden()
        height = self.height()
        self.log_panel.setVisible(opening)
        self.content.setSizePolicy(QSizePolicy.Policy.Expanding,
                                   QSizePolicy.Policy.Expanding if opening else QSizePolicy.Policy.Maximum)
        self.update_log_buttons()
        self.content.layout().activate()
        self.layout().activate()
        if self.isMaximized() or self.isFullScreen():
            self.log_growth = 0
            return
        if opening:
            screen = self.screen().availableGeometry()
            available = screen.height() - (self.frameGeometry().height() - self.height())
            self.log_growth = max(0, min(self.sizeHint().height(), available) - height)
            self.resize(self.width(), height + self.log_growth)
            if self.isVisible() and self.frameGeometry().bottom() > screen.bottom():
                self.move(self.x(), max(screen.top(), screen.bottom() + 1 - self.frameGeometry().height()))
        elif self.log_growth:
            self.resize(self.width(), max(self.sizeHint().height(), height - self.log_growth))
            self.log_growth = 0

    def show_step(self, active):
        self.active = active
        for label, step in zip(self.steps, msg.STEPS):
            label.set_step(active, self.text(step))

    def stage_message(self, step):
        return msg.STAGE.format(number=self.active, count=len(self.steps), step=step)

    def stage(self, number):
        self.show_step(number)
        self.bar.setRange(0, 0)
        message = self.stage_message(msg.STEPS[number - 1])
        self.append(message, message)

    def append(self, line, status=None):
        self.entries.append(line)
        self.log.appendPlainText(self.text(line))
        if status is not None:
            self.set_status(status)
