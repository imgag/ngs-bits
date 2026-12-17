#ifndef OUTPUTWORKER_H
#define OUTPUTWORKER_H

#include <QRunnable>
#include <QString>
#include "Auxilary.h"

class OutputWorker
	: public QRunnable
{
public:
	OutputWorker(AnalysisQueue& queue, const QString& output_filename);
	void run() override;

private:
	AnalysisQueue& queue_;
	const QString output_filename_;
};

#endif // OUTPUTWORKER_H
