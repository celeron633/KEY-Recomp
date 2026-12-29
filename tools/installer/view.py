# SPDX-License-Identifier: GPL-3.0-only
"""Setup widgets and the state that must survive a language change."""

from collections import deque

from PyQt6.QtCore import Qt
from PyQt6.QtWidgets import (QHBoxLayout, QLabel, QLineEdit, QPlainTextEdit, QProgressBar,
                             QPushButton, QVBoxLayout, QWidget)

from pipeline import build
import setup_messages as msg
from theme import Banner, Card, FabricButton, FabricCheckBox, Linen, STYLE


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

        layout = QVBoxLayout(self)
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

        self.log = QPlainTextEdit(readOnly=True)
        self.log.setMaximumBlockCount(self.entries.maxlen)
        self.log.setMinimumHeight(135)
        self.log.hide()
        layout.addWidget(self.log)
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
        layout.addWidget(card)
        return edit, button

    def progress_card(self):
        card = Card("#97bf89")
        self.labels.append((card.heading, msg.PROGRESS))
        self.status = QLabel(objectName="stage")
        self.status.setWordWrap(True)
        self.status.setTextFormat(Qt.TextFormat.PlainText)
        card.body.addWidget(self.status)
        self.bar = QProgressBar()
        self.bar.setFixedHeight(10)
        self.bar.setTextVisible(False)
        self.bar.setValue(0)
        card.body.addWidget(self.bar)
        card.body.addSpacing(4)
        self.steps = [QLabel(objectName="hint") for _ in msg.STEPS]
        for step in self.steps:
            card.body.addWidget(step)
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

    def text(self, message):
        return message[self.language.currentIndex()] if isinstance(message, msg.Message) else message

    def refresh_language(self):
        self.setWindowTitle(self.text(msg.TITLE))
        self.language.setAccessibleName(self.text(msg.LANGUAGE))
        for widget, message in self.labels:
            widget.setText(self.text(message))
        self.image.setPlaceholderText(self.text(msg.IMAGE_PLACEHOLDER.format(formats=build.IMAGE_FORMATS)))
        self.show_step(self.active)
        self.set_action(self.current_action)
        self.set_status(self.current_status)
        self.update_log_button()
        scroll = self.log.verticalScrollBar()
        position = scroll.value() if scroll.value() < scroll.maximum() else None
        self.log.setPlainText("\n".join(self.text(entry) for entry in self.entries))
        scroll.setValue(scroll.maximum() if position is None else position)

    def set_status(self, message):
        self.current_status = message
        self.status.setText(self.text(message))

    def set_action(self, message):
        self.current_action = message
        self.action.setText(self.text(message))

    def update_log_button(self):
        self.detail.setText(self.text(msg.SHOW_LOG if self.log.isHidden() else msg.HIDE_LOG))

    def toggle_log(self):
        self.log.setVisible(self.log.isHidden())
        self.update_log_button()
        self.resize(self.width(), self.sizeHint().height())

    def show_step(self, active):
        self.active = active
        for i, (label, step) in enumerate(zip(self.steps, msg.STEPS), 1):
            prefix = "✓" if i < active else "●" if i == active else "○"
            label.setText(prefix + "    " + self.text(step))
            label.setStyleSheet("color: #a2486c; font-weight: bold" if i == active else "")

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
