#include "HtmlEngine.h"
#include "EndpointManager.h"
#include "HttpUtils.h"
#include "ToolBase.h"
#include <QApplication>
#include <QTextStream>
#include <QUrl>
#include <algorithm>

HtmlEngine::HtmlEngine()
{
}

HtmlEngine& HtmlEngine::instance()
{
	static HtmlEngine html_engine;
	return html_engine;
}

QString HtmlEngine::getPageHeader(const QString& page_title, const QString& extra_styles)
{
	return QStringLiteral(R"html(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>%1</title>
<style>
* { box-sizing: border-box; }
body {
	margin: 0;
	min-height: 100vh;
	padding: clamp(1rem, 4vw, 3rem) 1rem;
	display: flex;
	flex-direction: column;
	align-items: center;
	background: #f1f5f9;
	color: #354e64;
	font: .9375rem/1.5 system-ui, sans-serif;
	overflow-wrap: anywhere;
}
main {
	--pad: clamp(1rem, 3vw, 2rem);
	width: min(100%, 70rem);
	background: white;
	border-radius: 1rem;
	box-shadow: 0 1rem 3rem -1.5rem #14395838, 0 0 0 1px #1439580d;
}
header {
	padding: var(--pad);
	border-radius: 1rem 1rem 0 0;
	background: radial-gradient(circle, #ffffff1a 1px, transparent 1px) right / 20px 20px,
	            linear-gradient(110deg, #0d233d, #123b61 68%, #105867);
	color: white;
}
nav { display: flex; justify-content: space-between; flex-wrap: wrap; gap: .75rem; }
a { display: inline-flex; align-items: center; gap: .625rem; color: #155e9b; text-decoration: none; }
a:hover { text-decoration: underline; text-underline-offset: .2em; }
a:focus-visible { outline: 3px solid currentColor; outline-offset: 3px; }
a svg { width: 1.25rem; height: 1.25rem; flex: none; fill: currentColor; }
header a { color: #79efdb; font-weight: 600; }
h1 {
	margin: .5rem 0 0;
	font-size: clamp(1.5rem, 4vw, 2rem);
	line-height: 1.25;
	letter-spacing: -.035em;
	text-wrap: balance;
}
footer {
	margin: 1.5rem 0 auto;
	color: #53687c;
	font-size: .8125rem;
	text-align: center;
	text-wrap: balance;
}
thead {
	position: sticky;
	top: 0;
	background: #f6f9fc;
	color: #465e73;
	font-size: .8125rem;
	font-weight: 600;
}
td, p.empty { border-top: 1px solid #e1e9f0; }
tbody tr:hover { background: #f6fafc; }
.empty { padding: var(--pad); margin: 0; text-align: center; }

body > svg { display: none; }
table { width: 100%; border-spacing: 0; table-layout: fixed; font-variant-numeric: tabular-nums; }
th, td { padding: .875rem var(--pad); text-align: left; }
th:nth-child(2) { width: 10rem; }
th:last-child { width: 15rem; }
td:first-child a { vertical-align: middle; font-weight: 500; }
td svg { color: #087c72; }
@media (max-width: 42rem) {
	header a { font-size: .8125rem; gap: .375rem; }
	table, tbody { display: block; }
	thead { display: none; }
	tr { display: grid; grid-template-columns: auto 1fr; padding: 1rem; gap: .5rem 1rem; }
	tr + tr { border-top: 1px solid #e1e9f0; }
	td { padding: 0; border: 0; font-size: .8125rem; }
	td:first-child { grid-column: 1 / -1; font-size: .9375rem; }
	td:nth-child(3)::after { content: " UTC"; }
}
.response { max-width: 44rem; margin-top: auto; }
pre { margin: 0; padding: var(--pad); white-space: pre-wrap; font: 1rem/1.6 monospace; }
%2
</style>
</head>
<body>
)html").arg(page_title.toHtmlEscaped(), extra_styles);
}

QString HtmlEngine::pageBanner(const QString& title, const QString& parent_link)
{
	return QStringLiteral(R"html(<header>
<nav>
<a href="/">
	<svg viewBox="0 0 24 24" aria-hidden="true">
		<g fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round">
			<path d="M3 20C3 4 21 20 21 4M4 21C20 21 4 3 20 3M5 15l4 4M9 10l5 5M15 5l4 4"/>
		</g>
	</svg>
	GSvar server
</a>
%1
</nav>
<h1>%2</h1>
</header>
)html").arg(parent_link, title.toHtmlEscaped());
}

QString HtmlEngine::getPageFooter()
{
	return "</main>\n<footer>" + QApplication::applicationName().toHtmlEscaped() + " version "
			+ ToolBase::version().toHtmlEscaped() + "</footer>\n</body>\n</html>\n";
}

QString HtmlEngine::getResponsePageTemplate(const QString& title, const QString& message)
{
	return getPageHeader(title) + "<main class=\"response\">\n" + pageBanner(title)
			+ "<pre>" + message.toHtmlEscaped() + "</pre>\n" + getPageFooter();
}

QString HtmlEngine::convertIconNameToString(const FolderItemIcon& in)
{
	switch(in)
	{
		case TO_PARENT_FOLDER: return "up_dir";
		case GENERIC_FILE: return "generic_file";
		case BINARY_FILE: return "binary_file";
		case CODE_FILE: return "code_file";
		case PICTURE_FILE: return "picture_file";
		case TEXT_FILE: return "text_file";
		case TABLE_FILE: return "table_file";
		case FOLDER: return "folder";
	};
	return "";
}

QString HtmlEngine::createFolderListingHeader(const QString& folder_name, const QString& parent_folder_link)
{
	QString parent_link;
	if (!parent_folder_link.isEmpty())
	{
		parent_link = createFolderItemLink("Parent folder", parent_folder_link, FolderItemIcon::TO_PARENT_FOLDER);
	}

	return "<main>\n" + pageBanner(folder_name, parent_link)
			+ "<table>\n<thead><tr><th scope=\"col\">Name</th><th scope=\"col\">Size</th>"
			  "<th scope=\"col\">Modified (UTC)</th></tr></thead>\n<tbody>\n";
}

QString HtmlEngine::createFolderListingElements(const QList<FolderItem>& in, const QString& cur_folder_url, const QString token)
{
	QString output;
	QTextStream stream(&output);

	if (in.isEmpty())
	{
		stream << "<tr><td class=\"empty\" colspan=\"3\">This folder is empty.</td></tr>\n";
	}

	for (int i = 0; i < in.count(); ++i)
	{
		long double size = in[i].size;
		QString size_units = "Bytes";
		if (in[i].size >= 1024)
		{
			size = size/1024.0;
			size_units = "KB";
		}

		if (in[i].size >= (1024*1024))
		{
			size = size/1024.0;
			size_units = "MB";
		}

		if (in[i].size >= (1024*1024*1024))
		{
			size = size/1024.0;
			size_units = "GB";
		}

		const QString url = cur_folder_url + in[i].name + "?token=" + token;
		stream << "<tr><td>" << createFolderItemLink(in[i].name, url, getIconType(in[i])) << "</td>"
			   << "<td>" << QString::number(size, 'g', 5) << " " << size_units << "</td>"
			   << "<td>" << in[i].modified.toUTC().toString("hh:mm:ss dd.MM.yyyy") << "</td></tr>\n";
	}
	stream << "</tbody></table>\n";
	return output;
}

QString HtmlEngine::getFolderIcons()
{
	QString output;
	QTextStream stream(&output);

	stream << "<svg aria-hidden=\"true\">\n";
	stream << "				<symbol id=\"up_dir\" viewBox=\"0 0 16 16\">\n";
	stream << "					<path fill-rule=\"evenodd\" d=\"M4.854 1.146a.5.5 0 0 0-.708 0l-4 4a.5.5 0 1 0 .708.708L4 2.707V12.5A2.5 2.5 0 0 0 6.5 15h8a.5.5 0 0 0 0-1h-8A1.5 1.5 0 0 1 5 12.5V2.707l3.146 3.147a.5.5 0 1 0 .708-.708l-4-4z\"/>\n";
	stream << "				</symbol>\n";
	stream << "				<symbol id=\"generic_file\" viewBox=\"0 0 16 16\">\n";
	stream << "					<path d=\"M4 0h5.5v1H4a1 1 0 0 0-1 1v12a1 1 0 0 0 1 1h8a1 1 0 0 0 1-1V4.5h1V14a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V2a2 2 0 0 1 2-2z\"/>\n";
	stream << "					<path d=\"M9.5 3V0L14 4.5h-3A1.5 1.5 0 0 1 9.5 3z\"/>\n";
	stream << "				</symbol>\n";
	stream << "				<symbol id=\"binary_file\" viewBox=\"0 0 16 16\">\n";
	stream << "					<path fill-rule=\"evenodd\" d=\"M4 0h8a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V2a2 2 0 0 1 2-2zm0 1a1 1 0 0 0-1 1v12a1 1 0 0 0 1 1h8a1 1 0 0 0 1-1V2a1 1 0 0 0-1-1H4z\"/>\n";
	stream << "					<path d=\"M5.526 13.09c.976 0 1.524-.79 1.524-2.205 0-1.412-.548-2.203-1.524-2.203-.978 0-1.526.79-1.526 2.203 0 1.415.548 2.206 1.526 2.206zm-.832-2.205c0-1.05.29-1.612.832-1.612.358 0 .607.247.733.721L4.7 11.137a6.749 6.749 0 0 1-.006-.252zm.832 1.614c-.36 0-.606-.246-.732-.718l1.556-1.145c.003.079.005.164.005.249 0 1.052-.29 1.614-.829 1.614zm5.329.501v-.595H9.73V8.772h-.69l-1.19.786v.688L8.986 9.5h.05v2.906h-1.18V13h3z\"/>\n";
	stream << "				</symbol>\n";
	stream << "				<symbol id=\"code_file\" viewBox=\"0 0 16 16\">\n";
	stream << "					<path d=\"M4 0h5.5v1H4a1 1 0 0 0-1 1v12a1 1 0 0 0 1 1h8a1 1 0 0 0 1-1V4.5h1V14a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V2a2 2 0 0 1 2-2z\"/>\n";
	stream << "					<path d=\"M9.5 3V0L14 4.5h-3A1.5 1.5 0 0 1 9.5 3z\"/>\n";
	stream << "					<path fill-rule=\"evenodd\" d=\"M8.646 6.646a.5.5 0 0 1 .708 0l2 2a.5.5 0 0 1 0 .708l-2 2a.5.5 0 0 1-.708-.708L10.293 9 8.646 7.354a.5.5 0 0 1 0-.708zm-1.292 0a.5.5 0 0 0-.708 0l-2 2a.5.5 0 0 0 0 .708l2 2a.5.5 0 0 0 .708-.708L5.707 9l1.647-1.646a.5.5 0 0 0 0-.708z\"/>\n";
	stream << "				</symbol>\n";
	stream << "				<symbol id=\"picture_file\" viewBox=\"0 0 16 16\">\n";
	stream << "					<path fill-rule=\"evenodd\" d=\"M12 16a2 2 0 0 0 2-2V4.5L9.5 0H4a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h8zM3 2a1 1 0 0 1 1-1h5.5v2A1.5 1.5 0 0 0 11 4.5h2V10l-2.083-2.083a.5.5 0 0 0-.76.063L8 11 5.835 9.7a.5.5 0 0 0-.611.076L3 12V2z\"/>\n";
	stream << "					<path fill-rule=\"evenodd\" d=\"M6.502 7a1.5 1.5 0 1 0 0-3 1.5 1.5 0 0 0 0 3z\"/>\n";
	stream << "				</symbol>\n";
	stream << "				<symbol id=\"text_file\" viewBox=\"0 0 16 16\">\n";
	stream << "					<path d=\"M4 0h5.5v1H4a1 1 0 0 0-1 1v12a1 1 0 0 0 1 1h8a1 1 0 0 0 1-1V4.5h1V14a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V2a2 2 0 0 1 2-2z\"/>\n";
	stream << "					<path d=\"M9.5 3V0L14 4.5h-3A1.5 1.5 0 0 1 9.5 3z\"/>\n";
	stream << "					<path fill-rule=\"evenodd\" d=\"M5 11.5a.5.5 0 0 1 .5-.5h2a.5.5 0 0 1 0 1h-2a.5.5 0 0 1-.5-.5zm0-2a.5.5 0 0 1 .5-.5h5a.5.5 0 0 1 0 1h-5a.5.5 0 0 1-.5-.5zm0-2a.5.5 0 0 1 .5-.5h5a.5.5 0 0 1 0 1h-5a.5.5 0 0 1-.5-.5z\"/>\n";
	stream << "				</symbol>\n";
	stream << "				<symbol id=\"table_file\" viewBox=\"0 0 16 16\">\n";
	stream << "					<path fill-rule=\"evenodd\" d=\"M5 10H3V9h10v1h-3v2h3v1h-3v2H9v-2H6v2H5v-2H3v-1h2v-2zm1 0v2h3v-2H6z\"/>\n";
	stream << "					<path d=\"M4 0h5.5v1H4a1 1 0 0 0-1 1v12a1 1 0 0 0 1 1h8a1 1 0 0 0 1-1V4.5h1V14a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V2a2 2 0 0 1 2-2z\"/>\n";
	stream << "					<path d=\"M9.5 3V0L14 4.5h-3A1.5 1.5 0 0 1 9.5 3z\"/>\n";
	stream << "				</symbol>\n";
	stream << "				<symbol id=\"folder\" viewBox=\"0 0 16 16\">\n";
	stream << "					<path d=\"M9.828 4a3 3 0 0 1-2.12-.879l-.83-.828A1 1 0 0 0 6.173 2H2.5a1 1 0 0 0-1 .981L1.546 4h-1L.5 3a2 2 0 0 1 2-2h3.672a2 2 0 0 1 1.414.586l.828.828A2 2 0 0 0 9.828 3v1z\"/>\n";
	stream << "					<path fill-rule=\"evenodd\" d=\"M13.81 4H2.19a1 1 0 0 0-.996 1.09l.637 7a1 1 0 0 0 .995.91h10.348a1 1 0 0 0 .995-.91l.637-7A1 1 0 0 0 13.81 4zM2.19 3A2 2 0 0 0 .198 5.181l.637 7A2 2 0 0 0 2.826 14h10.348a2 2 0 0 0 1.991-1.819l.637-7A2 2 0 0 0 13.81 3H2.19z\"/>\n";
	stream << "				</symbol>\n";
	stream << "			</svg>\n";

	return output;
}


FolderItemIcon HtmlEngine::getIconType(const FolderItem& item)
{
	if (item.is_folder) return FolderItemIcon::FOLDER;

	QString found_extention = "";
	QList<QString> name_items = item.name.split(".");
	if (name_items.count()>0) found_extention = name_items[name_items.count()-1];

	if (HtmlEngine::instance().BINARY_EXT.indexOf(found_extention)>-1) return FolderItemIcon::BINARY_FILE;
	if (HtmlEngine::instance().CODE_EXT.indexOf(found_extention)>-1) return FolderItemIcon::CODE_FILE;
	if (HtmlEngine::instance().PICTURE_EXT.indexOf(found_extention)>-1) return FolderItemIcon::PICTURE_FILE;
	if (HtmlEngine::instance().TEXT_EXT.indexOf(found_extention)>-1) return FolderItemIcon::TEXT_FILE;
	if (HtmlEngine::instance().TABLE_EXT.indexOf(found_extention)>-1) return FolderItemIcon::TABLE_FILE;

	return FolderItemIcon::GENERIC_FILE;
}

QString HtmlEngine::createFolderItemLink(const QString& name, const QString& url, const FolderItemIcon& type)
{
	return "<a href=\"" + url.toHtmlEscaped() + "\"><svg aria-hidden=\"true\"><use href=\"#"
			+ convertIconNameToString(type) + "\"/></svg><span>" + name.toHtmlEscaped() + "</span></a>";
}

// API reference
namespace
{
QString shellQuote(QString text)
{
	return "'" + text.replace("'", "'\\''") + "'";
}

QString authLabel(AuthType auth)
{
	switch (auth)
	{
		case AuthType::NONE: return "Public";
		case AuthType::USER_TOKEN: return "User token";
		case AuthType::DB_TOKEN: return "Database token (GSvar client only)";
		case AuthType::HTTP_BASIC_AUTH: return "HTTP Basic";
	}
	return {};
}

QString location(ParamProps::ParamCategory category)
{
	switch (category)
	{
		case ParamProps::PATH_PARAM: return "Path";
		case ParamProps::GET_URL_PARAM: return "Query";
		case ParamProps::POST_URL_ENCODED: return "Form";
		case ParamProps::POST_FORM_DATA: return "Multipart";
		case ParamProps::POST_OCTET_STREAM: return "Body";
		case ParamProps::AUTH_HEADER: return "Authorization header";
		case ParamProps::ANY: return "Query, form or header";
	}
	return {};
}

ParamProps::ParamCategory exampleLocation(const Endpoint& endpoint, const ParamProps& param)
{
	if (param.category != ParamProps::ANY) return param.category;

	// Several GET handlers propagate the query token to returned file URLs.
	// Session POSTs such as logout read it from the form instead.
	if (endpoint.method == RequestMethod::GET) return ParamProps::GET_URL_PARAM;
	if (endpoint.method == RequestMethod::POST) return ParamProps::POST_URL_ENCODED;
	return ParamProps::AUTH_HEADER;
}

QString curlExample(const Endpoint& endpoint, const QString& base_url, const QStringList& keys)
{
	QString url = base_url + endpoint.url;
	QStringList query, options;

	if (endpoint.authentication_type == AuthType::HTTP_BASIC_AUTH)
	{
		options << "--user 'YOUR_USERNAME'";
	}
	else if (endpoint.authentication_type == AuthType::USER_TOKEN && !endpoint.params.contains("token"))
	{
		options << "--header 'Authorization: Bearer YOUR_TOKEN'";
	}

	for (const QString& name : keys)
	{
		const ParamProps& param = endpoint.params[name];
		if (param.is_optional && param.example.isEmpty()) continue;

		const QString value = param.example.isEmpty() ? "YOUR_" + name.toUpper() : param.example;
		switch (exampleLocation(endpoint, param))
		{
			case ParamProps::PATH_PARAM:
				url += "/" + QUrl::toPercentEncoding(value);
				break;
			case ParamProps::GET_URL_PARAM:
				query << QUrl::toPercentEncoding(name) + "=" + QUrl::toPercentEncoding(value);
				break;
			case ParamProps::POST_URL_ENCODED:
				options << "--data " + shellQuote(name + "=" + value);
				break;
			case ParamProps::POST_FORM_DATA:
				options << "--form " + shellQuote(name + "=" + value);
				break;
			case ParamProps::POST_OCTET_STREAM:
				options << "--header 'Content-Type: application/octet-stream'" << "--data-binary " + shellQuote("@" + value);
				break;
			case ParamProps::AUTH_HEADER:
				options << "--header " + shellQuote("Authorization: Bearer " + value);
				break;
			case ParamProps::ANY:
				break;
		}
	}
	if (!query.isEmpty()) url += "?" + query.join("&");

	const QString action = endpoint.method == RequestMethod::HEAD ? "--head" : "-X " + HttpUtils::convertMethodTypeToString(endpoint.method).toUpper();
	options.prepend("curl " + action + " " + shellQuote(url));
	return options.join(" \\\n  ");
}

void writeOperation(QTextStream& out, const Endpoint& endpoint, const QString& base_url, bool open)
{
	const QString method = HttpUtils::convertMethodTypeToString(endpoint.method).toUpper();
	// QMap sorts by name. Required path segments must precede optional ones.
	auto keys = endpoint.params.keys();
	std::stable_partition(keys.begin(), keys.end(), [&](const QString& name) { return !endpoint.params[name].is_optional; });
	QString path = "/" + endpoint.url;
	for (const QString& name : keys)
	{
		if (endpoint.params[name].category == ParamProps::PATH_PARAM) path += "/{" + name + "}";
	}

	out << "<details class=\"" << method << "\"" << (open ? " open" : "") << ">\n"
		<< "<summary><span class=\"method\">" << method << "</span> <code>" << path.toHtmlEscaped()
		<< "</code> <span class=\"description\">" << endpoint.comment.toHtmlEscaped() << "</span>";
	if (endpoint.authentication_type != AuthType::NONE)
	{
		out << "<svg viewBox=\"0 0 24 24\" role=\"img\"><title>" << authLabel(endpoint.authentication_type)
			<< "</title><rect x=\"5\" y=\"10\" width=\"14\" height=\"11\" rx=\"2\"/><path d=\"M8 10V7a4 4 0 0 1 8 0v3M12 14v3\"/></svg>";
	}
	out << "</summary>\n<section><p><strong>Authentication</strong> " << authLabel(endpoint.authentication_type) << "</p>\n";
	if (keys.isEmpty())
	{
		out << "<p>No parameters</p>\n";
	}
	else
	{
		out << "<h2>Parameters</h2>\n<dl>\n";
		for (const QString& name : keys)
		{
			const auto& param = endpoint.params[name];
			out << "<div><dt><code>" << name.toHtmlEscaped() << "</code> "
				<< (param.is_optional ? "Optional" : "<b>Required</b>") << "</dt><dd>" << location(exampleLocation(endpoint, param))
				<< "</dd><dd>" << param.comment.toHtmlEscaped() << "</dd></div>\n";
		}
		out << "</dl>\n";
	}
	out << "<figure><figcaption>curl example<button hidden type=\"button\">Copy</button></figcaption>\n"
		<< "<pre><code>" << curlExample(endpoint, base_url, keys).toHtmlEscaped() << "</code></pre></figure>\n</section>\n</details>\n";
}

const auto api_styles = QStringLiteral(R"css(
.api { font-size: .875rem; padding-bottom: var(--pad); }
.api header code { color: #d3e2ef; font-size: .875rem; }
.tools:not([hidden]) {
	display: flex;
	align-items: center;
	gap: .75rem;
	flex-wrap: wrap;
	padding: 1.25rem var(--pad);
	background: #f6f9fc;
	border-bottom: 1px solid #e1e9f0;
}
input, button, select {
	background: white;
	color: #233f57;
	font: inherit;
	padding: .55rem .8rem;
	border: 1px solid #b6c8d8;
	border-radius: .5rem;
}
input { flex: 1 1 16rem; min-width: 0; }
button, summary, select { cursor: pointer; }
button { font-weight: 600; }
button:hover { background: #e7f1ff; }
button:disabled { opacity: .6; cursor: default; }
:focus-visible { outline: 3px solid #087ab4; outline-offset: 2px; }
.intro { margin: 1.25rem var(--pad); display: flex; flex-wrap: wrap; gap: .5rem 1rem; }
output { color: #112840; font-weight: 700; }
details {
	--accent: #516579;
	--tint: #f5f7fa;
	--line: #b6c8d8;
	margin: .75rem var(--pad) 0;
	border-radius: .625rem;
	border: 1px solid var(--line);
}
.GET { --accent: #176bc2; --tint: #eef6ff; --line: #a4cdf8; }
.POST { --accent: #087c61; --tint: #edf9f5; --line: #98d7c6; }
.PUT, .PATCH { --accent: #a6510b; --tint: #fff7ec; --line: #efbe84; }
.HEAD { --accent: #7051ad; --tint: #f6f3ff; --line: #cabbec; }
.DELETE { --accent: #b03441; --tint: #fff1f2; --line: #f2b1b8; }
summary {
	display: grid;
	grid-template-columns: 4.5rem minmax(0, auto) 1fr 1.125rem .875rem;
	align-items: center;
	gap: 1rem;
	padding: .875rem 1.125rem;
	list-style: none;
	background: var(--tint);
	border-radius: .5625rem;
}
summary::-webkit-details-marker { display: none; }
summary:hover { box-shadow: inset 0 0 0 1px var(--accent); }
summary::after {
	content: "";
	grid-column: 5;
	grid-row: 1;
	width: .5rem;
	height: .5rem;
	border: solid #425c74;
	border-width: 0 2px 2px 0;
	transform: rotate(45deg);
}
details[open] summary { border-radius: .625rem .625rem 0 0; border-bottom: 1px solid var(--line); }
details[open] summary::after { transform: rotate(225deg); }
.method { font: bold .875rem/2rem monospace; color: white; text-align: center; background: var(--accent); border-radius: .375rem; }
summary code { font: bold .9375rem monospace; color: #112840; }
summary svg { grid-column: 4; width: 100%; fill: none; stroke: #53687c; stroke-width: 2; }
section { padding: clamp(1rem, 2.5vw, 1.5rem); }
section p { margin: 0 0 .5rem; }
strong, h2 { font-size: .9375rem; color: #112840; margin-right: .5rem; }
h2 { margin: 1.25rem 0 .5rem; }
dl { margin: 0; }
dl div { display: grid; grid-template-columns: 30% 16% 1fr; gap: .75rem; border-top: 1px solid #e1e9f0; padding: .75rem 0; }
dt { color: #53687c; font-size: .8125rem; }
dt code { color: #112840; font: bold .875rem monospace; margin-right: .375rem; }
dt b { color: #a33543; font-size: .75rem; }
dd { margin: 0; }
figure { margin: 1rem 0 0; background: #10273f; color: white; border-radius: .625rem; }
figcaption {
	padding: .625rem 1rem;
	display: flex;
	justify-content: space-between;
	align-items: center;
	background: #193550;
	border-radius: .625rem .625rem 0 0;
	font-weight: 600;
}
figcaption button { color: white; background: transparent; padding: .25rem .75rem; border-color: #8398ac; font-size: .8125rem; }
figcaption button:hover { background: #355773; }
figure pre { color: #a2fae6; padding: 1.125rem; font-size: .875rem; tab-size: 4; }
@media (max-width: 55rem) {
	summary { grid-template-columns: 3.75rem 1fr 1.125rem .75rem; gap: .75rem; padding: .875rem; }
	summary::after { grid-column: 4; }
	summary svg { grid-column: 3; grid-row: 1; }
	.description { grid-column: 1 / -1; grid-row: 2; }
	dl div { grid-template-columns: 1fr auto; gap: .25rem .625rem; }
	dd:last-child { grid-column: 1 / -1; }
}
@media (max-width: 36rem) {
	input { flex-basis: 100%; }
	.tools > button, select { flex: 1; padding-inline: .5rem; }
	summary { gap: .5rem; padding: .75rem; }
	summary code { font-size: .8125rem; }
	dl div { display: block; }
	dd:first-of-type { font-size: .8125rem; color: #53687c; margin: .2rem 0; }
}
)css");

const auto api_controls = QStringLiteral(R"html(<script>
const operations = Array.from(document.querySelectorAll('details'));
const search = document.querySelector('input');
const methods = document.querySelector('select');
const toggle = document.querySelector('.tools button');
const count = document.querySelector('output');
const empty = document.querySelector('.empty');
const visible = () => operations.filter(op => !op.hidden);

function updateToggle() {
    const rows = visible();
    toggle.disabled = rows.length === 0;
    toggle.textContent = rows.length && rows.every(op => op.open) ? 'Collapse all' : 'Expand all';
}
function filter() {
    const query = search.value.toLowerCase().trim();
    for (const op of operations) {
        const matches = op.querySelector('summary').textContent + ' ' + (op.querySelector('dl')?.textContent || '');
        op.hidden = (methods.value && op.className !== methods.value) || !matches.toLowerCase().includes(query);
    }
    const n = visible().length;
    count.textContent = n + (n === 1 ? ' operation' : ' operations');
    empty.hidden = n !== 0;
    updateToggle();
}
for (const method of new Set(operations.map(op => op.className).sort())) {
    methods.add(new Option(method, method));
}
search.oninput = methods.onchange = filter;
toggle.onclick = () => {
    const rows = visible();
    const expand = rows.some(op => !op.open);
    for (const op of rows) op.open = expand;
};
for (const op of operations) {
    op.ontoggle = updateToggle;
    const copy = op.querySelector('button');
    copy.hidden = false;
    copy.onclick = async () => {
        const code = op.querySelector('pre code');
        try {
            await navigator.clipboard.writeText(code.textContent);
            copy.textContent = 'Copied';
        } catch {
            window.getSelection().selectAllChildren(code);
            copy.textContent = 'Text selected';
        }
        setTimeout(() => copy.textContent = 'Copy', 2000);
    };
}
document.querySelector('.tools').hidden = operations.length < 2;
filter();
</script>
)html");
}

QString HtmlEngine::getApiReferencePage(const QList<Endpoint>& endpoints, const QString& base_url)
{
	QString output;
	QTextStream out(&output);
	const QString title = "API reference";
	out << getPageHeader(title, api_styles) << "<main class=\"api\">\n"
		<< pageBanner(title, "<code>" + base_url.toHtmlEscaped() + "</code>");
	if (!endpoints.isEmpty())
	{
		out << R"html(<div class="tools" hidden>
<input type="search" aria-label="Filter operations" placeholder="Search endpoints and parameters">
<select aria-label="HTTP method"><option value="">All methods</option></select>
<button type="button">Expand all</button>
</div>
<p class="intro"><output>)html" << endpoints.size() << (endpoints.size() == 1 ? " operation" : " operations")
			<< "</output>Replace sample values and file paths before running curl.</p>\n";
		for (const Endpoint& endpoint : endpoints)
		{
			writeOperation(out, endpoint, base_url, endpoints.size() == 1);
		}
	}
	out << "<p class=\"empty\"" << (endpoints.isEmpty() ? "" : " hidden") << ">No matching endpoints.</p>\n";
	if (!endpoints.isEmpty()) out << api_controls;
	out << getPageFooter();
	return output;
}
