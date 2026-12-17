#ifndef SEARCHLINEEDIT_H
#define SEARCHLINEEDIT_H

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>

//Search field with pipe-separated clipboard input.
class SearchLineEdit : public QLineEdit
{
public:
	explicit SearchLineEdit(QWidget* parent = nullptr) : QLineEdit(parent) {}

protected:
	void keyPressEvent(QKeyEvent* event) override
	{
		if (event->matches(QKeySequence::Paste) && !isReadOnly())
		{
			pasteNormalized();
			event->accept();
			return;
		}
		QLineEdit::keyPressEvent(event);
	}

	void contextMenuEvent(QContextMenuEvent* event) override
	{
		QMenu menu(this);
		menu.addAction(tr("Undo"), this, &QLineEdit::undo)->setEnabled(!isReadOnly() && isUndoAvailable());
		menu.addAction(tr("Redo"), this, &QLineEdit::redo)->setEnabled(!isReadOnly() && isRedoAvailable());
		menu.addSeparator();
		menu.addAction(tr("Cut"), this, &QLineEdit::cut)->setEnabled(!isReadOnly() && hasSelectedText());
		menu.addAction(tr("Copy"), this, &QLineEdit::copy)->setEnabled(hasSelectedText());
		menu.addAction(tr("Paste"), this, &SearchLineEdit::pasteNormalized)->setEnabled(!isReadOnly() && !QApplication::clipboard()->text().isEmpty());
		menu.addAction(tr("Delete"), this, [this]() { insert(QString()); })->setEnabled(!isReadOnly() && hasSelectedText());
		menu.addSeparator();
		menu.addAction(tr("Select All"), this, &QLineEdit::selectAll)->setEnabled(!text().isEmpty());
		menu.exec(event->globalPos());
	}

private:
	void pasteNormalized()
	{
		QString input = QApplication::clipboard()->text();
		input.replace('\r', '|');
		input.replace('\n', '|');
		QStringList parts;
		foreach(QString part, input.split('|'))
		{
			part = part.trimmed();
			if (!part.isEmpty()) parts << part;
		}
		insert(parts.join('|'));
	}
};

#endif // SEARCHLINEEDIT_H
