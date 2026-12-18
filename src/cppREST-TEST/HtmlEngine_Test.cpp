#ifndef HTMLENGINE_TEST_H
#define HTMLENGINE_TEST_H

#include "TestFramework.h"
#include "EndpointManager.h"
#include "HtmlEngine.h"

TEST_CLASS(HtmlEngine_Test)
{
private:
	TEST_METHOD(test_response_page)
	{
		const QString html = HtmlEngine::getResponsePageTemplate("Error & details", "GET /file\nMissing <sample>");
		IS_TRUE(html.contains("<style>"));
		IS_FALSE(html.contains("<link"));
		IS_FALSE(html.contains("<script"));
		IS_TRUE(html.contains("Error &amp; details"));
		IS_TRUE(html.contains("GET /file\nMissing &lt;sample&gt;"));
	}

	TEST_METHOD(test_api_reference)
	{
		Endpoint update{"update", {}, RequestMethod::POST, ContentType::TEXT_HTML, AuthType::NONE, "Change a file", nullptr};
		Endpoint read{"read", {}, RequestMethod::GET, ContentType::TEXT_HTML, AuthType::NONE, "Read a file", nullptr};
		read.params.insert("name", {ParamProps::PATH_PARAM, false, "Name of <file>"});
		const QString html = EndpointManager::getEndpointHelpTemplate({update, read});
		IS_TRUE(html.contains("Read a file"));
		IS_TRUE(html.indexOf("Change a file") > html.indexOf("Read a file"));
		IS_TRUE(html.contains("Name of &lt;file&gt;"));
		I_EQUAL(html.count("<details "), 2);
		I_EQUAL(html.count("<pre><code>curl "), 2);
		IS_TRUE(html.contains("curl -X GET"));
		IS_TRUE(html.contains("curl -X POST"));
		IS_FALSE(html.contains("<script src="));
		IS_FALSE(html.contains("<link"));
	}

	TEST_METHOD(test_curl_examples)
	{
		const QString base = "https://example.org/v1/";
		Endpoint file{"temp", {}, RequestMethod::HEAD, ContentType::TEXT_HTML, AuthType::USER_TOKEN, "File size", nullptr};
		file.params.insert("id", {ParamProps::PATH_PARAM, false, "ID"});
		file.params.insert("filename", {ParamProps::PATH_PARAM, true, "File", "a b.txt"});
		file.params.insert("token", {ParamProps::ANY, false, "Session token"});
		QString html = HtmlEngine::getApiReferencePage({file}, base);
		IS_TRUE(html.contains("/temp/{id}/{filename}"));
		IS_TRUE(html.contains("curl --head 'https://example.org/v1/temp/YOUR_ID/a%20b.txt'"));
		IS_TRUE(html.contains("--header 'Authorization: Bearer YOUR_TOKEN'"));

		Endpoint login{"login", {}, RequestMethod::POST, ContentType::TEXT_PLAIN, AuthType::NONE, "Log in", nullptr};
		login.params.insert("name", {ParamProps::POST_URL_ENCODED, false, "Name", "O'Neil"});
		login.params.insert("password", {ParamProps::POST_URL_ENCODED, false, "Password"});
		html = HtmlEngine::getApiReferencePage({login}, base);
		IS_TRUE(html.contains("--data 'name=O'\\''Neil'"));
		IS_TRUE(html.contains("--data 'password=YOUR_PASSWORD'"));

		Endpoint save{"save", {}, RequestMethod::PUT, ContentType::APPLICATION_JSON, AuthType::USER_TOKEN, "Save", nullptr};
		save.params.insert("id", {ParamProps::GET_URL_PARAM, false, "ID", "123"});
		save.params.insert("type", {ParamProps::GET_URL_PARAM, true, "Type", "a&b"});
		save.params.insert("limit", {ParamProps::GET_URL_PARAM, true, "Limit"});
		html = HtmlEngine::getApiReferencePage({save}, base);
		IS_TRUE(html.contains("<code>id</code> <b>Required</b>"));
		IS_TRUE(html.contains("<code>limit</code> Optional"));
		IS_TRUE(html.contains("curl -X PUT 'https://example.org/v1/save?id=123&amp;type=a%26b'"));
		IS_FALSE(html.contains("--data-binary"));
	}

	TEST_METHOD(test_folder_listing)
	{
		const FolderItem file{"A & B.txt", false, 2048, QDateTime::fromSecsSinceEpoch(0)};
		const QString html = HtmlEngine::createFolderListingElements({file}, "/files/", "test");
		IS_TRUE(html.contains("href=\"/files/A &amp; B.txt?token=test\""));
		IS_TRUE(html.contains(">A &amp; B.txt<"));
		IS_TRUE(html.contains("2 KB"));
		IS_TRUE(html.contains("00:00:00 01.01.1970"));
		IS_FALSE(HtmlEngine::createFolderListingHeader("Root", "").contains("Parent folder"));
	}

	TEST_METHOD(test_convertIconNameToString)
	{
		QString icon = HtmlEngine::convertIconNameToString(FolderItemIcon::TO_PARENT_FOLDER);
		S_EQUAL(icon, "up_dir");

		icon = HtmlEngine::convertIconNameToString(FolderItemIcon::GENERIC_FILE);
		S_EQUAL(icon, "generic_file");

		icon = HtmlEngine::convertIconNameToString(FolderItemIcon::BINARY_FILE);
		S_EQUAL(icon, "binary_file");

		icon = HtmlEngine::convertIconNameToString(FolderItemIcon::CODE_FILE);
		S_EQUAL(icon, "code_file");

		icon = HtmlEngine::convertIconNameToString(FolderItemIcon::PICTURE_FILE);
		S_EQUAL(icon, "picture_file");

		icon = HtmlEngine::convertIconNameToString(FolderItemIcon::TEXT_FILE);
		S_EQUAL(icon, "text_file");

		icon = HtmlEngine::convertIconNameToString(FolderItemIcon::TABLE_FILE);
		S_EQUAL(icon, "table_file");

		icon = HtmlEngine::convertIconNameToString(FolderItemIcon::FOLDER);
		S_EQUAL(icon, "folder");
	}
};

#endif // HTMLENGINE_TEST_H
