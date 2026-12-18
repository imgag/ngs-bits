#include <QCoreApplication>
#include <QCommandLineParser>
#include <QProcessEnvironment>
#include "Log.h"
#include "ServerWrapper.h"
#include "ServerHelper.h"
#include "ServerController.h"
#include "ServerDB.h"
#include "UrlManager.h"
#include "SessionManager.h"
#include "ToolBase.h"
#include "EndpointManager.h"
#include <csignal>
#include <unistd.h>
#include <sys/types.h>
#include <cstdio>

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	QCoreApplication::setApplicationVersion(ToolBase::version());

	QCommandLineParser parser;
	parser.setApplicationDescription("GSvar server - documentation at https://github.com/imgag/ngs-bits/blob/master/doc/GSvarServer/index.md");
    parser.addHelpOption();
    parser.addVersionOption();
	QCommandLineOption httpsServerPortOption(QStringList() << "p" << "port",
			QCoreApplication::translate("main", "HTTPS server port number"),
			QCoreApplication::translate("main", "https_port"));
	parser.addOption(httpsServerPortOption);
	parser.process(app);
	QString server_port_cli = parser.value(httpsServerPortOption);

    Log::setFileName(ServerHelper::getCurrentServerLogFile());
    Log::setCMDEnabled(true);
    Log::appInfo();

	EndpointManager::appendEndpoint(Endpoint{
						"",
						QMap<QString, ParamProps>{},
						RequestMethod::GET,
						ContentType::TEXT_HTML,
						AuthType::NONE,
						"Index page with general information",
						&ServerController::serveResourceAsset
					});
	EndpointManager::appendEndpoint(Endpoint{
						"",
						QMap<QString, ParamProps>{},
						RequestMethod::HEAD,
						ContentType::TEXT_HTML,
						AuthType::NONE,
						"Size of the index page with general information",
						&ServerController::serveResourceAsset
					});
	EndpointManager::appendEndpoint(Endpoint{
						"favicon.ico",
						QMap<QString, ParamProps>{},
						RequestMethod::GET,
						ContentType::IMAGE_PNG,
						AuthType::NONE,
						"Favicon to avoid warnings from the browser",
						&ServerController::serveResourceAsset
					});
	EndpointManager::appendEndpoint(Endpoint{
						"info",
						QMap<QString, ParamProps>{},
						RequestMethod::GET,
						ContentType::APPLICATION_JSON,
						AuthType::NONE,
						"General information about this API",
						&ServerController::serveResourceAsset
					});
	EndpointManager::appendEndpoint(Endpoint{
                        "assets",
						QMap<QString, ParamProps>{
                           {"filename", ParamProps{ParamProps::ParamCategory::PATH_PARAM, true, "Name of the asset file to be served"}}
						},
						RequestMethod::GET,
						ContentType::APPLICATION_OCTET_STREAM,
						AuthType::NONE,
                        "Asset file used for the testing purposes",
						&ServerController::serveResourceAsset
				   });
	EndpointManager::appendEndpoint(Endpoint{
                        "assets",
						QMap<QString, ParamProps>{
                           {"filename", ParamProps{ParamProps::ParamCategory::PATH_PARAM, false, "Name of the asset file to be served"}}
						},
						RequestMethod::HEAD,
						ContentType::APPLICATION_OCTET_STREAM,
						AuthType::NONE,
                        "Size of the asset file used for the testing purposes",
						&ServerController::serveResourceAsset
				   });

	EndpointManager::appendEndpoint(Endpoint{
						"static",
						QMap<QString, ParamProps>{
						   {"filename", ParamProps{ParamProps::ParamCategory::PATH_PARAM, true, "Name of the file to be served"}},
						   {"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::TEXT_HTML,
						AuthType::USER_TOKEN,
						"Static content served from the server root folder (defined in the config file)",
						&ServerController::serveStaticFromServerRoot
				   });

	EndpointManager::appendEndpoint(Endpoint{
						"static",
						QMap<QString, ParamProps>{
						   {"filename", ParamProps{ParamProps::ParamCategory::PATH_PARAM, false, "Name of the file to be served"}},
						   {"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::HEAD,
						ContentType::TEXT_HTML,
						AuthType::USER_TOKEN,
						"Size of the static content served from the server root folder (defined in the config file)",
						&ServerController::serveStaticFromServerRoot
				   });

	EndpointManager::appendEndpoint(Endpoint{
						"genome",
						QMap<QString, ParamProps>{
						   {"filename", ParamProps{ParamProps::ParamCategory::PATH_PARAM, true, "Name of the file to be served"}}
						},
						RequestMethod::GET,
						ContentType::TEXT_HTML,
						AuthType::NONE,
						"Genome stored on the server",
						&ServerController::serveStaticServerGenomes
				   });

	EndpointManager::appendEndpoint(Endpoint{
						"genome",
						QMap<QString, ParamProps>{
						   {"filename", ParamProps{ParamProps::ParamCategory::PATH_PARAM, false, "Name of the file to be served"}}
						},
						RequestMethod::HEAD,
						ContentType::TEXT_HTML,
						AuthType::NONE,
						"Size of the genome stored on the server",
						&ServerController::serveStaticServerGenomes
				   });


	EndpointManager::appendEndpoint(Endpoint{
						"temp",
						QMap<QString, ParamProps>{
						   {"id", ParamProps{ParamProps::ParamCategory::PATH_PARAM, false, "Unique id pointing to a file"}},
						   {"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::TEXT_HTML,
						AuthType::USER_TOKEN,
						"Static file served via secure temporary URL",
						&ServerController::serveStaticFromTempUrl
				   });

	EndpointManager::appendEndpoint(Endpoint{
						"temp",
						QMap<QString, ParamProps>{
							{"id", ParamProps{ParamProps::ParamCategory::PATH_PARAM, false, "Unique id pointing to a folder"}},
							{"filename", ParamProps{ParamProps::ParamCategory::PATH_PARAM, true, "Filename in a folder with a temporary URL"}},
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::HEAD,
						ContentType::TEXT_HTML,
						AuthType::USER_TOKEN,
						"Size of the static file served via secure temporary URL",
						&ServerController::serveStaticFromTempUrl
				   });

	EndpointManager::appendEndpoint(Endpoint{
						"help",
						QMap<QString, ParamProps>{
						   {"endpoint", ParamProps{ParamProps::ParamCategory::PATH_PARAM, true,
							"Endpoint path the help is requested for. Help for all endpoints wiil be provided, if this parameter is ommited"}}
						},
						RequestMethod::GET,
						ContentType::TEXT_HTML,
						AuthType::NONE,
						"Help page on the usage of the endpoints",
						&ServerController::serveEndpointHelp
					});

	EndpointManager::appendEndpoint(Endpoint{
						"file_location",
						QMap<QString, ParamProps> {
						   {"ps_url_id", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "An id of a temporary URL pointing to a specific processed sample"}},
						   {"type", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, true, "Format of the requested file(s)"}},
						   {"path", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, true, "Returns an absolute path on the server, if set to 'absolute'"}},
						   {"locus", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, true, "Locus for repeat expansion image"}},
						   {"multiple_files", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, true, "Flag indicating that we expect a single file/list of files"}},
						   {"return_if_missing", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, true, "Return file info, if the file is missing"}},
						   {"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"Retrieve file location information for specific file types",
						&ServerController::locateFileByType
					});

	EndpointManager::appendEndpoint(Endpoint{
						"prolong_url",
						QMap<QString, ParamProps> {
							{"ps_url_id", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "An id of a temporary URL pointing to a specific processed sample"}},
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::TEXT_PLAIN,
						AuthType::USER_TOKEN,
						"Refreshes lifetimes for all URLs related to the given processed sample",
						&ServerController::prolongUrl
					});

	EndpointManager::appendEndpoint(Endpoint{
						"processed_sample_path",
						QMap<QString, ParamProps> {
						   {"ps_id", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "Processed sample id"}},
                           {"type", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "File type"}},
						   {"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"Temporary URL leading to a specific project file (based on the processed sample id)",
                        &ServerController::getProcessedSamplePath
					});

	EndpointManager::appendEndpoint(Endpoint{
						"processed_sample_files",
						QMap<QString, ParamProps> {
							{"ps_id", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "Processed sample id"}},
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"List of files inside a specific processed sample folder",
						&ServerController::getProcessedSampleFiles
					});

	EndpointManager::appendEndpoint(Endpoint{
						"project_folder",
						QMap<QString, ParamProps> {
							{"id", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "Project id"}},
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"Reads the project folder on the server and checks if there is any data in every processed sample folder",
						&ServerController::checkProjectFolder
					});

	EndpointManager::appendEndpoint(Endpoint{
						"project_folder_settings",
						QMap<QString, ParamProps> {
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"Reads the server configuration and returns a list of locations for all exisitng project types",
						&ServerController::getProjectFolderSettings
					});

	EndpointManager::appendEndpoint(Endpoint{
						"analysis_job_gsvar_file",
						QMap<QString, ParamProps> {
						   {"job_id", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "Analysis job id"}},
						   {"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"FileLocation object with the information about GSvar for the corresponding analysis job",
						&ServerController::getAnalysisJobGSvarFile
					});

	EndpointManager::appendEndpoint(Endpoint{
						"analysis_job_last_update",
						QMap<QString, ParamProps> {
						   {"job_id", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "Analysis job id"}},
						   {"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"Date and time (in seconds) of the last log file modification for the specific analysis job",
						&ServerController::getAnalysisJobLastUpdate
					});

	EndpointManager::appendEndpoint(Endpoint{
						"analysis_job_log",
						QMap<QString, ParamProps> {
						   {"job_id", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "Analysis job id"}},
						   {"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"Analysis job log file",
						&ServerController::getAnalysisJobLog
					});

	EndpointManager::appendEndpoint(Endpoint{
						"project_file",
						QMap<QString, ParamProps> {
						   {"ps_url_id", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "An id of a temporary URL pointing to a specific processed sample"}},
						   {"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::PUT,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"Update an existing project file (GSvar file)",
						&ServerController::saveProjectFile
					});

	EndpointManager::appendEndpoint(Endpoint{
						"ps_regions",
						QMap<QString, ParamProps> {
						   {"sys_id", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "Processing system id"}},
						   {"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::TEXT_PLAIN,
						AuthType::USER_TOKEN,
						"Processing system regions",
						&ServerController::getProcessingSystemRegions
					});

	EndpointManager::appendEndpoint(Endpoint{
						"ps_genes",
						QMap<QString, ParamProps> {
						   {"sys_id", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "Processing system id"}},
						   {"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::TEXT_PLAIN,
						AuthType::USER_TOKEN,
						"Processing system genes",
						&ServerController::getProcessingSystemGenes
					});

	EndpointManager::appendEndpoint(Endpoint{
						"secondary_analyses",
						QMap<QString, ParamProps> {
							{"ps_name", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "Processed sample name"}},
							{"type", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "Analysis type"}},
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"Secondary analyses list",
						&ServerController::getSecondaryAnalyses
					});

	EndpointManager::appendEndpoint(Endpoint{
						"rna_fusion_pics",
						QMap<QString, ParamProps> {
							{"rna_id", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "RNA id"}},
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"List RNA fusion plots needed for a report",
						&ServerController::getRnaFusionPics
					});
	EndpointManager::appendEndpoint(Endpoint{
						"rna_expression_plots",
						QMap<QString, ParamProps> {
							{"rna_id", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "RNA id"}},
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::GET,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"List RNA expression plots needed for a report",
						&ServerController::getRnaExpressionPlots
					});
	EndpointManager::appendEndpoint(Endpoint{
						"current_client",
						QMap<QString, ParamProps> {},
						RequestMethod::GET,
						ContentType::APPLICATION_JSON,
						AuthType::NONE,
						"Information about the latest available desktop client application",
						&ServerController::getCurrentClientInfo
					});

	EndpointManager::appendEndpoint(Endpoint{
						"notification",
						QMap<QString, ParamProps> {},
						RequestMethod::GET,
						ContentType::APPLICATION_JSON,
						AuthType::NONE,
						"Information for the users of the desktop client (i.e. updates, maintenance, potential downtimes)",
						&ServerController::getCurrentNotification
					});
	EndpointManager::appendEndpoint(Endpoint{
						"low_coverage_regions",
						QMap<QString, ParamProps>{
							{"roi", ParamProps{ParamProps::ParamCategory::POST_FORM_DATA, true, "Regions of interest"}},
							{"bam_url_id", ParamProps{ParamProps::ParamCategory::POST_FORM_DATA, true, "An id of a temporary URL pointing to a BAM file"}},
							{"cutoff", ParamProps{ParamProps::ParamCategory::POST_FORM_DATA, true, "Cutoff value"}},
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_PLAIN,
						AuthType::USER_TOKEN,
						"Calculates low coverage regions",
						&ServerController::calculateLowCoverage
					});
	EndpointManager::appendEndpoint(Endpoint{
						"avg_coverage_gaps",
						QMap<QString, ParamProps>{
                            {"roi", ParamProps{ParamProps::ParamCategory::POST_FORM_DATA, true, "Regions of interest"}},
							{"bam_url_id", ParamProps{ParamProps::ParamCategory::POST_FORM_DATA, true, "An id of a temporary URL pointing to a BAM file"}},
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_PLAIN,
						AuthType::USER_TOKEN,
						"Calculates average coverage for gaps",
						&ServerController::calculateAvgCoverage
					});
	EndpointManager::appendEndpoint(Endpoint{
						"target_region_read_depth",
						QMap<QString, ParamProps>{
                            {"roi", ParamProps{ParamProps::ParamCategory::POST_FORM_DATA, true, "Regions of interest"}},
							{"bam_url_id", ParamProps{ParamProps::ParamCategory::POST_FORM_DATA, true, "An id of a temporary URL pointing to a BAM file"}},
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_PLAIN,
						AuthType::USER_TOKEN,
						"Calculates target region read depth used in germline report",
						&ServerController::calculateTargetRegionReadDepth
					});

	EndpointManager::appendEndpoint(Endpoint{
						"multi_sample_analysis_info",
						QMap<QString, ParamProps>{
							{"analyses", ParamProps{ParamProps::ParamCategory::POST_FORM_DATA, true, "List of available analyses"}},
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"Creates a list of analysis names for multi-samples",
						&ServerController::getMultiSampleAnalysisInfo
					});

	EndpointManager::appendEndpoint(Endpoint{
						"aidiva_score",
						QMap<QString, ParamProps>{
							{"ps_name", ParamProps{ParamProps::ParamCategory::POST_URL_ENCODED, false, "Processed sample name"}},
							{"hpo_list", ParamProps{ParamProps::ParamCategory::POST_URL_ENCODED, false, "Comma-speparated list of HPO terms: HP:XXXXXX,HP:XXXXXX"}},
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_PLAIN,
						AuthType::USER_TOKEN,
						"Annotates a VCF file with aiDIVA score",
						&ServerController::annotateWithAiDivaScore
					});

	EndpointManager::appendEndpoint(Endpoint{
						"upload",
						QMap<QString, ParamProps>{
                            {"ps_url_id", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, true, "An id of a temporary URL pointing to a specific processed sample"}},
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::APPLICATION_OCTET_STREAM,
						AuthType::USER_TOKEN,
						"File upload to a folder on the server",
						&ServerController::uploadFile
					});

	EndpointManager::appendEndpoint(Endpoint{
						"clear_cache",
						QMap<QString, ParamProps>{
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"Clear user permissions cache",
						&ServerController::clearPermissionsCache
					});

	EndpointManager::appendEndpoint(Endpoint{
						"variant_annotation",
						QMap<QString, ParamProps>{							
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::APPLICATION_OCTET_STREAM,
						AuthType::USER_TOKEN,
						"Variant annotation by using megSAP",
						&ServerController::annotateVariant
					});

	EndpointManager::appendEndpoint(Endpoint{
						"project",
						QMap<QString, ParamProps>{
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_XML,
						AuthType::USER_TOKEN,
						"Adds a new project to the database",
						&ServerController::addProjectToDb
					});
	EndpointManager::appendEndpoint(Endpoint{
						"processing_system",
						QMap<QString, ParamProps>{
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_XML,
						AuthType::USER_TOKEN,
						"Adds a new processing system to the database",
						&ServerController::addProcessingSystemToDb
					});
	EndpointManager::appendEndpoint(Endpoint{
						"device",
						QMap<QString, ParamProps>{
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_XML,
						AuthType::USER_TOKEN,
						"Adds a new device to the database",
						&ServerController::addDeviceToDb
					});
	EndpointManager::appendEndpoint(Endpoint{
						"sequencing_run",
						QMap<QString, ParamProps>{
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_XML,
						AuthType::USER_TOKEN,
						"Adds a new sequencing run to the database",
						&ServerController::addSequencingRunToDb
					});
	EndpointManager::appendEndpoint(Endpoint{
						"sample",
						QMap<QString, ParamProps>{
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_XML,
						AuthType::USER_TOKEN,
						"Adds a new sample to the database",
						&ServerController::addSampleToDb
					});

	EndpointManager::appendEndpoint(Endpoint{
						"sample_relations",
						QMap<QString, ParamProps>{
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_XML,
						AuthType::USER_TOKEN,
						"Adds a new sample relation (between two samples) to the database",
						&ServerController::addSampleRelationToDb
					});

	EndpointManager::appendEndpoint(Endpoint{
						"processed_sample",
						QMap<QString, ParamProps>{
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_XML,
						AuthType::USER_TOKEN,
						"Adds a new processed sample to the database",
						&ServerController::addProcessedSampleToDb
					});
	EndpointManager::appendEndpoint(Endpoint{
						"sender",
						QMap<QString, ParamProps>{
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_XML,
						AuthType::USER_TOKEN,
						"Adds a new sender to the database",
						&ServerController::addSenderToDb
					});

	EndpointManager::appendEndpoint(Endpoint{
						"user",
						QMap<QString, ParamProps>{
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_XML,
						AuthType::USER_TOKEN,
						"Adds a new user to the database",
						&ServerController::addUserToDb
	});

    EndpointManager::appendEndpoint(Endpoint{
                        "blat_search",
                        QMap<QString, ParamProps> {
                            {"sequence", ParamProps{ParamProps::ParamCategory::GET_URL_PARAM, false, "sequence"}}
                        },
                        RequestMethod::GET,
                        ContentType::APPLICATION_JSON,
                        AuthType::NONE,
                        "BLAT search for a given sequence and genome",
                        &ServerController::performBlatSearch
                    });

	EndpointManager::appendEndpoint(Endpoint{
						"login",
						QMap<QString, ParamProps>{
							{"name", ParamProps{ParamProps::ParamCategory::POST_URL_ENCODED, false, "User name"}},
							{"password", ParamProps{ParamProps::ParamCategory::POST_URL_ENCODED, false, "Password"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_PLAIN,
						AuthType::NONE,
						"Secure token generation, the token will be used to access protected resources and to perform  certain API calls",
						&ServerController::performLogin
					});
	EndpointManager::appendEndpoint(Endpoint{
						"session",
						QMap<QString, ParamProps>{
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token to identify the session"}},
						},
						RequestMethod::GET,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"Information about the session linked to the given token",
						&ServerController::getSessionInfo
					});
	EndpointManager::appendEndpoint(Endpoint{
						"validate_credentials",
						QMap<QString, ParamProps>{
							{"name", ParamProps{ParamProps::ParamCategory::POST_URL_ENCODED, false, "User name"}},
							{"password", ParamProps{ParamProps::ParamCategory::POST_URL_ENCODED, false, "Password"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_PLAIN,
						AuthType::NONE,
						"Checks if provided GSvar credentials are valid",
						&ServerController::validateCredentials
					});
	EndpointManager::appendEndpoint(Endpoint{
						"db_token",
						QMap<QString, ParamProps>{
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token to identify the session"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_PLAIN,
						AuthType::USER_TOKEN,
						"Secure token generation for accessing the database credentials",
						&ServerController::getDbToken
					});
	EndpointManager::appendEndpoint(Endpoint{
						"secret",
						QMap<QString, ParamProps>{
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token to identify the session"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_PLAIN,
						AuthType::USER_TOKEN,
						"Secret string used for extra security while requesting sensitive data",
						&ServerController::getRandomSecret
	});
	EndpointManager::appendEndpoint(Endpoint{
						"ngsd_credentials",
						QMap<QString, ParamProps>{
							{"dbtoken", ParamProps{ParamProps::ParamCategory::POST_URL_ENCODED, false, "Secure token for the database credentials"}},
							{"secret", ParamProps{ParamProps::ParamCategory::POST_URL_ENCODED, false, "Secret known to a client and to the server"}}
						},
						RequestMethod::POST,
						ContentType::APPLICATION_JSON,
						AuthType::DB_TOKEN,
						"Sends NGSD credentials to the GSvar client application",
						&ServerController::getNgsdCredentials
					});
	EndpointManager::appendEndpoint(Endpoint{
						"genlab_credentials",
						QMap<QString, ParamProps>{
							{"dbtoken", ParamProps{ParamProps::ParamCategory::POST_URL_ENCODED, false, "Secure token for the database credentials"}},
							{"secret", ParamProps{ParamProps::ParamCategory::POST_URL_ENCODED, false, "Secret known to a client and to the server"}}
						},
						RequestMethod::POST,
						ContentType::APPLICATION_JSON,
						AuthType::DB_TOKEN,
						"Sends Genlab database credentials to the GSvar client application",
						&ServerController::getGenlabCredentials
					});
	EndpointManager::appendEndpoint(Endpoint{
						"llm_credentials",
						QMap<QString, ParamProps>{
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token to identify the session"}},
							{"llm_name", ParamProps{ParamProps::ParamCategory::POST_URL_ENCODED, false, "LLM configuration name, e.g. frontier, frontier1, local or local2"}},
							{"secret", ParamProps{ParamProps::ParamCategory::POST_URL_ENCODED, false, "Secret known to a client and to the server"}}
						},
						RequestMethod::POST,
						ContentType::APPLICATION_JSON,
						AuthType::USER_TOKEN,
						"Sends credentials for accessing LLMs (within the local network and from third-party providers)",
						&ServerController::getLlmCredentials
					});
	EndpointManager::appendEndpoint(Endpoint{
						"logout",
						QMap<QString, ParamProps>{
							{"token", ParamProps{ParamProps::ParamCategory::ANY, false, "Secure token received after a successful login"}}
						},
						RequestMethod::POST,
						ContentType::TEXT_PLAIN,
						AuthType::USER_TOKEN,
						"Secure token invalidation, after this step the token cannot longer be used",
						&ServerController::performLogout
					});

	int server_internal_port = 0; // needed if we have a revese proxy, server_port will be used to create URL only
	try
	{
		server_internal_port = Settings::integer("server_internal_port");
	}
	catch (Exception& e)
	{
		Log::info("Reverse proxy configuration will not be applied: " + e.message());
		server_internal_port = 0;
	}

	int server_port = 0;
	if (!server_port_cli.isEmpty())
	{
		Log::info("HTTPS server port has been provided through the command line arguments:" + server_port_cli);
		server_port = server_port_cli.toInt();
	}
	else
	{
		server_port = Settings::integer("server_port");
	}
	if (server_port == 0)
	{
		Log::error("HTTPS port number is missing or invalid!");
		return EXIT_FAILURE;
	}

	Log::info("SSL version used for the build: " + QSslSocket::sslLibraryBuildVersionString());
	if (server_internal_port>0) server_port = server_internal_port; // Use only, if we need a reverse proxy
	ServerWrapper https_server(server_port);
	if (!https_server.isRunning())
	{
		Log::error("Could not start HTTPS server. Exiting...");
		return EXIT_FAILURE;
	}

	ServerHelper::setServerStartDateTime(QDateTime::currentDateTime());
    QString env_var_list;
    foreach (QString key, QProcessEnvironment::systemEnvironment().keys())
    {               
        env_var_list+=key + "=" + QProcessEnvironment::systemEnvironment().value(key)+"\n";
    }
    Log::info("List of all environment variables (" + QString::number(QProcessEnvironment::systemEnvironment().keys().count()) + " in total):\n"+env_var_list);

	try
	{
		ServerHelper::settingsValid(Settings::boolean("test_mode", true), true);
	}
	catch (Exception& e)
	{
		Log::error("Server has not been configured correctly: " + e.message());
		return EXIT_FAILURE;
	}

	try
	{
		ServerDB db = ServerDB();
		db.initDbIfEmpty();
		Log::info("Server database schema version in use: " + QString::number(db.getSchemaVersion()));
		if (db.getSchemaVersion() < db.EXPECTED_SCHEMA_VERSION)
		{
			Log::info("Schema has changed. Reinitializing the server database...");
			db.reinitializeDb();
			db.updateSchemaVersion(db.EXPECTED_SCHEMA_VERSION);
		}

		QList<UrlEntity> restored_urls = db.getAllUrls();
		for (int u = 0; u < restored_urls.count(); u++)
		{
			if (u==0)
			{
				Log::info("Url backup found: " + QString::number(restored_urls.count()));
			}
			UrlManager::addNewUrl(restored_urls[u]);
		}

		QList<Session> restored_sessions = db.getAllSessions();
		for (int s = 0; s < restored_sessions.count(); s++)
		{
			if (s==0)
			{
				Log::info("Session backup found: " + QString::number(restored_sessions.count()));
			}
			SessionManager::addNewSession(restored_sessions[s]);
		}
	}
	catch (DatabaseException& e)
	{
		Log::error("A database error has been detected while restoring sessions and URLs: " + e.message());
	}

	return app.exec();
}
