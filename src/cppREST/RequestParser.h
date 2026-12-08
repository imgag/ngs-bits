#ifndef REQUESTPARSER_H
#define REQUESTPARSER_H

#include "cppREST_global.h"
#include <QObject>
#include <QList>
#include <QRegularExpression>
#include "HttpRequest.h"

const QString empty_line = "\r\n\r\n";
const char end_of_line = '\n';
const QRegularExpression slash_regex(QStringLiteral("/+"));

class CPPRESTSHARED_EXPORT RequestParser : public QObject
{
	Q_OBJECT

public:
	RequestParser();
	HttpRequest parse(QByteArray *request) const;


private:	
	QList<QByteArray> getRawRequestHeaders(const QByteArray& input) const;
	QByteArray getRequestBody(const QByteArray& input) const;

	QList<QByteArray> getKeyValuePair(const QByteArray& input) const;
	QMap<QString, QString> getVariables(const QByteArray& input) const;
	QByteArray getVariableSequence(const QByteArray& url) const;
	QString getRequestPrefix(const QList<QString>& path_items) const;
	QString getRequestPath(const QList<QString>& path_items) const;
	QList<QString> getRequestPathParams(const QList<QString>& path_items) const;
	RequestMethod inferRequestMethod(const QByteArray& input) const;

	QList<int> getBoundaryStartPositions(const QByteArray& form, const QString& boundary) const;
	QString getMultipartFileName(const QByteArray& multipart_item) const;
	QByteArray getMultipartFileContent(const QByteArray& multipart_item) const;
};


#endif // REQUESTPARSER_H


