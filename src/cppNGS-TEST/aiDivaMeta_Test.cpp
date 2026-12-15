#include "TestFramework.h"
#include "aiDivaMeta.h"
#include <QHttpServer>
#include <QTcpServer>
#include <QJsonArray>
#include <QJsonDocument>

TEST_CLASS(aiDivaMeta_Test)
{
private:
	VariantList variants()
	{
		VariantList list;
		list.addCommentLine("##ANALYSISTYPE=GERMLINE_SINGLESAMPLE");
		list.addCommentLine("##SAMPLE=<ID=patient,Status=affected>");
		list.addAnnotation("patient", "Genotype");
		list.addAnnotation("coding_and_splicing", "Consequences");
		list.append(Variant("chr1", 1, 1, "A", "C", {"het", "PDGFRB:NM_1:missense_variant:MODERATE:1:c.1A>C:p.X:,PDGFRB:NM_2:missense_variant:MODERATE:1:c.1A>C:p.X:"}));
		list.append(Variant("chr1", 2, 2, "A", "C", {"hom", "EPS8L2:NM_3:stop_gained:HIGH:1:c.2A>C:p.X:"}));
		list.append(Variant("chrX", 3, 3, "A", "C", {"hemi", "MBTPS2:NM_4:splice_donor_variant:HIGH:1:c.3A>C:p.X:"}));
		return list;
	}

	PhenotypeList phenotypes()
	{
		PhenotypeList list;
		list << Phenotype("HP:0000365", "Hearing impairment");
		return list;
	}

	TEST_METHOD(input_and_sample_selection)
	{
		auto list = variants();
		const auto input = aiDivaMeta::inputObject(" Female ", 28, phenotypes(), list);
		S_EQUAL(input.value("patient").toObject().value("sex").toString(), "female");
		I_EQUAL(input.value("patient").toObject().value("age").toInt(), 28);
		S_EQUAL(input.value("phenotypes").toArray()[0].toString(), "Hearing impairment");
		const auto genes = input.value("candidate_genes").toArray();
		I_EQUAL(genes.size(), 3);
		S_EQUAL(genes[0].toObject().value("variant_type").toString(), "missense variant");
		S_EQUAL(genes[1].toObject().value("genotype").toString(), "homozygous");
		S_EQUAL(genes[2].toObject().value("genotype").toString(), "hemizygous");
		IS_THROWN(ArgumentException, aiDivaMeta::inputObject("female", -1, phenotypes(), list));
		IS_THROWN(ArgumentException, aiDivaMeta::inputObject("invalid", 28, phenotypes(), list));
		list.addCommentLine("##SAMPLE=<ID=sibling,Status=affected>");
		list.addAnnotation("sibling", "Genotype", "wt");
		IS_THROWN(ArgumentException, aiDivaMeta::inputObject("female", 28, phenotypes(), list));
		I_EQUAL(aiDivaMeta::inputObject("female", 28, phenotypes(), list, "sibling").value("candidate_genes").toArray().size(), 0);
		I_EQUAL(aiDivaMeta::inputObject("female", 28, phenotypes(), list, "patient").value("candidate_genes").toArray().size(), 3);
	}

	TEST_METHOD(request_and_response_validation)
	{
		QHttpServer server;
		QTcpServer listener;
		IS_TRUE(listener.listen(QHostAddress::LocalHost));
		server.bind(&listener);
		QJsonObject payload;
		QString completion = R"({"ranked_genes":[{"rank":1,"gene_name":"EPS8L2","explanation":"First candidate.","confidence":5},{"rank":2,"gene_name":"PDGFRB","explanation":"Second candidate.","confidence":2},{"rank":3,"gene_name":"MBTPS2","explanation":"Third candidate.","confidence":1}]})";
		QString finish_reason = "stop";
		server.route("/v1/chat/completions", QHttpServerRequest::Method::Post, [&](const QHttpServerRequest& request)
		{
			payload = QJsonDocument::fromJson(request.body()).object();
			return QHttpServerResponse(QJsonObject{{"choices", QJsonArray{QJsonObject{{"message", QJsonObject{{"content", completion}}}, {"finish_reason", finish_reason}}}}});
		});
		aiDivaMeta meta({QUrl(QString("http://127.0.0.1:%1/v1").arg(listener.serverPort())), "test-model", {}, {}, 3000});
		I_EQUAL(meta.rank("female", 28, phenotypes(), variants()).value("ranked_genes").toArray().size(), 3);
		S_EQUAL(payload.value("model").toString(), "test-model");
		I_EQUAL(payload.value("max_completion_tokens").toInt(), 3000);
		S_EQUAL(payload.value("reasoning_effort").toString(), "none");
		IS_TRUE(payload.value("response_format").toObject().value("json_schema").toObject().value("strict").toBool());
		const auto messages = payload.value("messages").toArray();
		IS_TRUE(messages[0].toObject().value("content").toString().startsWith("You are a clinical expert"));
		IS_TRUE(QJsonDocument::fromJson(messages[1].toObject().value("content").toString().toUtf8()).object()==aiDivaMeta::inputObject("female", 28, phenotypes(), variants()));
		finish_reason = "length";
		IS_THROWN(FileParseException, meta.rank("female", 28, phenotypes(), variants()));
		finish_reason = "stop";
		completion.replace("EPS8L2", "INVENTED");
		IS_THROWN(FileParseException, meta.rank("female", 28, phenotypes(), variants()));
		completion = "not JSON";
		IS_THROWN(FileParseException, meta.rank("female", 28, phenotypes(), variants()));
	}
};
