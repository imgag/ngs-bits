#include "RequestParser.h"
#include "Settings.h"
#include "Log.h"
#include "Exceptions.h"
#include "HttpUtils.h"
#include "ServerHelper.h"

RequestParser::RequestParser()
{
}

HttpRequest RequestParser::parse(QByteArray *request) const
{
    HttpRequest parsed_request;

    if (Settings::boolean("show_raw_request", true))
    {
        Log::info(*request);
    }

	QList<QByteArray> body = getRawRequestHeaders(*request);	
	for (int i = 0; i < body.count(); ++i)
	{
		// First line with method type and URL
		if (i == 0)
		{
			QList<QByteArray> request_info = body[i].split(' ');
			if (request_info.length() < 2)
			{
				THROW(Exception, "Cannot process the request. Probably the URL is missing or incorrect");
				return parsed_request;
			}
			parsed_request.setMethod(inferRequestMethod(request_info[0].toUpper()));

			QString path = QString(request_info[1]);
			path.replace(slash_regex, "/");
			QList<QString> path_items = path.split('/');

			parsed_request.setPrefix(getRequestPrefix(path_items));
			parsed_request.setPath(getRequestPath(path_items));
			parsed_request.setPathItems(getRequestPathParams(path_items));
			parsed_request.setUrlParams(getVariables(getVariableSequence(request_info[1])));
			continue;
		}

		// Reading headers and params
		int header_separator = body[i].indexOf(':');
		int param_separator = body[i].indexOf('=');
		if ((header_separator == -1) && (param_separator == -1) && (body[i].length() > 0))
		{
			THROW(Exception, "Malformed element: " + body[i]);
			return parsed_request;
		}

		if (header_separator > -1)
		{
			QList<QByteArray> header_values = body[i].mid(header_separator+1).trimmed().split(',');
			const QByteArray header_name = body[i].left(header_separator).toLower();

			for (const QByteArray& header_value : header_values)
			{
				const QByteArray value = header_value.trimmed();
				if (value.isEmpty()) continue;
				parsed_request.addHeader(header_name, value);
			}
		}
	}

	const QByteArray separator = "\r\n\r\n";
	const int header_end = request->indexOf(separator);

	if (header_end == -1) THROW(Exception, "HTTP header terminator not found");

	parsed_request.setBody(request->mid(header_end + separator.size()));
	parsed_request.setContentType(ContentType::TEXT_HTML); // default type, if the header is not found

	if (parsed_request.getHeaders().contains("content-type"))
	{
		QList<QString> headers = parsed_request.getHeaders()["content-type"];
		if (headers.isEmpty()) return parsed_request;

		QList<QString> content_type_header_list = headers[0].split(";");
		QString content_type;
		if (content_type_header_list.count() > 1)
        {
            content_type = content_type_header_list[0];
			QString boundary = "--" + content_type_header_list[1].trimmed().replace("boundary=", "", Qt::CaseInsensitive).replace("\"", "");

			// Parse mutipart form data request
			if ((HttpUtils::getContentTypeFromString(content_type) == ContentType::MULTIPART_FORM_DATA) && (!boundary.isEmpty()))
			{
				QByteArray form_body = parsed_request.getBody();				
				QList<QByteArray> multipart_list;

				// Getting starting positions of all boundaries from the multipart request body
				QList<int> boundary_start_positions = getBoundaryStartPositions(form_body, boundary);

				for (int p = 0; p < boundary_start_positions.count(); p++)
				{
					const int item_start = boundary_start_positions[p] + boundary.length();
					int item_end;

					if (p+1 < boundary_start_positions.count())
					{
						item_end = boundary_start_positions[p+1];
					}
					else
					{
						item_end = form_body.length();
					}

					// The CRLF immediately before the next boundary belongs
					// to the multipart framing, not to the part's content.
					if (item_end >= 2 && form_body.mid(item_end - 2, 2) == "\r\n") item_end -= 2;

					const int item_length = item_end - item_start;
					if (item_length < 0) THROW(Exception, "Invalid multipart boundary positions");

					QByteArray multipart_item = form_body.mid(item_start, item_length);

					// The closing boundary is followed by "--".
					if (multipart_item.startsWith("--")) continue;

					if (multipart_item!="--")
                    {
                        if (!multipart_item.toLower().contains("content-type"))
						{
							// Parse form paramenters (i.e. form fields)
							int name_pos = multipart_item.toLower().indexOf("name");
							multipart_item = multipart_item.mid(name_pos, multipart_item.length() - name_pos);

							// Get parameter value
							QString param_value;
							int value_start = multipart_item.indexOf(empty_line.toUtf8());
							if (value_start > -1)
							{
								param_value = multipart_item.mid(value_start+empty_line.length(), multipart_item.length()-(value_start+empty_line.length())).trimmed();
							}

							// Get parameter name
							QString param_key;
							int key_start = multipart_item.indexOf("=");
							if (key_start > -1)
							{
								param_key = multipart_item.mid(key_start, value_start - key_start).trimmed();
								if (param_key.startsWith("=\"")) param_key = param_key.remove(0,2);
								if (param_key.endsWith("\"")) param_key = param_key.remove(param_key.length()-1,1);
							}

							if ((!param_key.isEmpty()) && (!param_value.isEmpty())) parsed_request.addFormDataParam(param_key, param_value);
						}
						else
						{
                            // Parse file related content
                            if (parsed_request.getMultipartFileName().isEmpty())
                            {
                                parsed_request.setMultipartFileName(getMultipartFileName(multipart_item));
                                parsed_request.setMultipartFileContent(getMultipartFileContent(multipart_item));
                            }
						}
						multipart_list.append(multipart_item);
					}
				}
			}
		}
		else
		{
			content_type = headers[0];
		}
		parsed_request.setContentType(HttpUtils::getContentTypeFromString(content_type));
	}

	if (parsed_request.getContentType() == ContentType::APPLICATION_X_WWW_FORM_URLENCODED)
	{
		parsed_request.setFormUrlEncoded(getVariables(parsed_request.getBody()));
	}

	return parsed_request;
}

QList<QByteArray> RequestParser::getRawRequestHeaders(const QByteArray& input) const
{
	QList<QByteArray> output;

	int start = 0;
	const int input_size = input.size();
	const int eol_size = 1;

	while (start < input_size)
	{
		int end = input.indexOf(end_of_line, start);
		if (end == -1) end = input_size;

		QByteArray line = input.mid(start, end - start).trimmed();
		if (line.isEmpty()) break;

		output.append(std::move(line));

		if (end == input_size) break;
		start = end + eol_size;
	}

	return output;
}

QByteArray RequestParser::getRequestBody(const QByteArray& input) const
{
	QByteArray output;
	QList<QByteArray> request_items = input.split(end_of_line);
	bool passed_headers = false;
	for (int i = 0; i < request_items.count(); ++i)
	{
		if (request_items[i].trimmed().isEmpty()) passed_headers = true;
		if (passed_headers)
		{
			output.append(request_items[i]);
			output.append(end_of_line);
		}
	}

	return output.trimmed();
}

QList<QByteArray> RequestParser::getKeyValuePair(const QByteArray& input) const
{
	QList<QByteArray> result;
	if (input.indexOf('=')>-1) result = input.split('=');

	return result;
}

QMap<QString, QString> RequestParser::getVariables(const QByteArray& input) const
{
	QMap<QString, QString> result;
	int start = 0;

	while (start < input.size())
	{
		int end = input.indexOf('&', start);
		if (end == -1) end = input.size();
		const int equals = input.indexOf('=', start);

		if (equals >= start && equals < end)
		{
			if (input.indexOf('=', equals + 1) >= end || input.indexOf('=', equals + 1) == -1)
			{
				result.insert(QString(input.mid(start, equals - start)), QString(input.mid(equals + 1, end - equals - 1)));
			}
		}

		start = end + 1;
	}

	return result;
}

QByteArray RequestParser::getVariableSequence(const QByteArray& url) const
{
	const int start = url.indexOf('?');
	if (start == -1) return {};
	const int end = url.indexOf('?', start + 1);
	if (end == -1) return url.mid(start + 1);

	return url.mid(start + 1, end - start - 1);
}

QString RequestParser::getRequestPrefix(const QList<QString>& path_items) const
{
	if (path_items.count()>1)
	{
		return ServerHelper::getUrlWithoutParams(path_items[1]);
	}
	return "";
}

QString RequestParser::getRequestPath(const QList<QString>& path_items) const
{
	if (path_items.count()>2)
	{
		return ServerHelper::getUrlWithoutParams(path_items[2]);
	}
	return "";
}

QList<QString> RequestParser::getRequestPathParams(const QList<QString>& path_items) const
{
	QList<QString> params {};
	if (path_items.count()>3)
	{
		for (int p = 3; p < path_items.count(); ++p)
		{
			if (!path_items[p].trimmed().isEmpty())
			{
				QString current_item = path_items[p].trimmed();
				int param_separator = current_item.indexOf("?");
				if (param_separator > -1)
				{
					current_item = current_item.left(param_separator);
				}
				if (current_item.length() == 0) continue;
				params.append(current_item);
			}
		}
	}
	return params;
}

RequestMethod RequestParser::inferRequestMethod(const QByteArray& input) const
{
	const QByteArray method = input.toUpper();

	if (method == "GET")    return RequestMethod::GET;
	if (method == "POST")   return RequestMethod::POST;
	if (method == "DELETE") return RequestMethod::DELETE;
	if (method == "PUT")    return RequestMethod::PUT;
	if (method == "PATCH")  return RequestMethod::PATCH;
	if (method == "HEAD")   return RequestMethod::HEAD;

	THROW(ArgumentException, "Unsupported request method");
}

QList<int> RequestParser::getBoundaryStartPositions(const QByteArray& form, const QString& boundary) const
{
	QList<int> positions;
	const QByteArray marker = boundary.toUtf8();
	int pos = 0;

	while ((pos = form.indexOf(marker, pos)) != -1)
	{
		const int marker_end = pos + marker.size();
		const bool at_body_start = (pos == 0);
		const bool preceded_by_crlf = (pos >= 2 && form.mid(pos - 2, 2) == "\r\n");
		const bool followed_by_crlf = (form.mid(marker_end, 2) == "\r\n");
		const bool closing_boundary = (form.mid(marker_end, 2) == "--");
		if ((at_body_start || preceded_by_crlf) && (followed_by_crlf || closing_boundary)) positions.append(pos);

		pos = marker_end;
	}

	return positions;
}

QString RequestParser::getMultipartFileName(const QByteArray& multipart_item) const
{
	QByteArray key = "filename=\"";
	int start = multipart_item.indexOf(key);
	if (start == -1) return "";

	start += key.size();
	int end = multipart_item.indexOf('"', start);
	if (end == -1) return "";

	return QString::fromLatin1(multipart_item.mid(start, end - start));
}

QByteArray RequestParser::getMultipartFileContent(const QByteArray& multipart_item) const
{
	const QByteArray separator = empty_line.toUtf8();
	const int content_start = multipart_item.indexOf(separator);

	if (content_start == -1) return QByteArray();

	QByteArray content = multipart_item.mid(content_start + separator.size());

	// Remove the CRLF framing immediately before the next boundary,
	// but only if it is actually present.
	if (content.endsWith("\r\n")) content.chop(2);

	return content;
}