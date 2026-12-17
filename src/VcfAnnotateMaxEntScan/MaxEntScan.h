#ifndef MAXENTSCAN_H
#define MAXENTSCAN_H

#include <QByteArrayView>
#include <QVector>
#include <array>

// Read-only scoring tables shared by all annotation workers.
class MaxEntScan
{
public:
	enum Site { DONOR, ACCEPTOR };
	static int windowSize(Site site) { return site==DONOR ? 9 : 23; }

	MaxEntScan();
	static bool onlyACGT(QByteArrayView sequence);

	// Input sequences must contain only uppercase A, C, G and T.
	float score(QByteArrayView window, Site site) const;
	QPair<float, int> maxScore(QByteArrayView context, Site site) const;

private:
	float scoreWindow(quint64 window, Site site) const;

	std::array<float, 16> donor_consensus_;
	std::array<float, 16> acceptor_consensus_;
	QVector<float> donor_;
	std::array<QVector<float>, 9> acceptor_;
};

#endif // MAXENTSCAN_H
