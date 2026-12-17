#include "LoginManager.h"
#include "TestFramework.h"

TEST_CLASS(LoginManager_Test)
{
private:
	TEST_METHOD(llm_credentials_from_json)
	{
		LlmCredentials credentials = LoginManager::parseLlmCredentials(R"({"host":"api.example.org","port":"443","model":"provider/chat:1+2&x","api_key":"test-key"})", "provider/chat:1+2&x");
		S_EQUAL(credentials.host, "api.example.org");
		I_EQUAL(credentials.port, 443);
		S_EQUAL(credentials.model, "provider/chat:1+2&x");
		S_EQUAL(credentials.api_key, "test-key");

		LlmCredentials local = LoginManager::parseLlmCredentials(R"({"host":"localhost","port":"11434","model":"offline","api_key":""})", "offline");
		I_EQUAL(local.port, 11434);
		IS_TRUE(local.api_key.isEmpty());
	}

	TEST_METHOD(llm_credentials_invalid_response)
	{
		const QList<QByteArray> responses{
			"invalid json",
			R"({"host":"example.org","port":"443","model":"different","api_key":"wrong-key"})",
			R"({"host":"","port":"8080","model":"offline","api_key":""})",
			R"({"host":"localhost","port":"65536","model":"offline","api_key":""})",
			R"({"host":"localhost","port":"8080","model":"offline"})"
		};
		for (const QByteArray& response : responses)
		{
			IS_THROWN(FileParseException, LoginManager::parseLlmCredentials(response, "offline"));
		}
	}
};
