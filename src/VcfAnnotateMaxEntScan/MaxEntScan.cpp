#include "MaxEntScan.h"
#include "Helper.h"
#include <cmath>

namespace
{
	// The matrices use base-4 indices with A=0, C=1, G=2, T=3.
	constexpr auto base_codes = []()
	{
		std::array<int, 256> codes{};
		for (int& code : codes) code = -1;
		codes['A'] = 0;
		codes['C'] = 1;
		codes['G'] = 2;
		codes['T'] = 3;
		return codes;
	}();

	quint64 encode(QByteArrayView sequence)
	{
		quint64 result = 0;
		for (unsigned char base : sequence) result = (result << 2) | base_codes[base];
		return result;
	}

	// Extract a zero-based substring from a packed sequence, counting from the left.
	template<int length>
	quint64 bases(quint64 sequence, int start, int count)
	{
		return (sequence >> (2 * (length - start - count))) & ((quint64(1) << (2 * count)) - 1);
	}
}

MaxEntScan::MaxEntScan()
{
	const float background[] = {0.27f, 0.23f, 0.23f, 0.27f};
	const float donor_first[] = {0.004f, 0.0032f, 0.9896f, 0.0032f};
	const float donor_second[] = {0.0034f, 0.0039f, 0.0042f, 0.9884f};
	const float acceptor_first[] = {0.9903f, 0.0032f, 0.0034f, 0.0030f};
	const float acceptor_second[] = {0.0027f, 0.0037f, 0.9905f, 0.0030f};
	for (int i=0; i<4; ++i)
	{
		for (int j=0; j<4; ++j)
		{
			float bg = background[i] * background[j];
			donor_consensus_[4*i+j] = donor_first[i] * donor_second[j] / bg;
			acceptor_consensus_[4*i+j] = acceptor_first[i] * acceptor_second[j] / bg;
		}
	}

	donor_.resize(16384); // 4^7
	auto donor_file = Helper::openFileForReading(":/resources/score5_matrix.tsv");
	while (!donor_file->atEnd())
	{
		const QByteArray line = donor_file->readLine();
		const auto parts = Helper::fastSplit(line, '\t');
		if (parts.size()!=2 || parts[0].size()!=7 || !onlyACGT(parts[0])) THROW(FileParseException, "Invalid donor matrix row: " + line);
		donor_[encode(parts[0])] = parts[1].toFloat();
	}

	// Five 7-base tables followed by the four overlapping 3- or 4-base tables.
	const int sizes[] = {16384, 16384, 16384, 16384, 16384, 64, 256, 64, 256};
	for (int i=0; i<9; ++i) acceptor_[i].resize(sizes[i]);
	auto acceptor_file = Helper::openFileForReading(":/resources/score3_matrix.tsv");
	while (!acceptor_file->atEnd())
	{
		const QByteArray line = acceptor_file->readLine();
		const auto parts = Helper::fastSplit(line, '\t');
		if (parts.size()!=3) THROW(FileParseException, "Invalid acceptor matrix row: " + line);
		int table = parts[0].toInt();
		int index = parts[1].toInt();
		if (table<0 || table>=9 || index<0 || index>=sizes[table]) THROW(FileParseException, "Invalid acceptor matrix index: " + line);
		acceptor_[table][index] = parts[2].toFloat();
	}
}

bool MaxEntScan::onlyACGT(QByteArrayView sequence)
{
	for (unsigned char base : sequence)
	{
		if (base_codes[base]<0) return false;
	}
	return !sequence.isEmpty();
}

float MaxEntScan::scoreWindow(quint64 window, Site site) const
{
	// Separate the two consensus bases before indexing the remaining bases.
	if (site==DONOR)
	{
		float consensus = donor_consensus_[bases<9>(window, 3, 2)];
		quint64 rest = (bases<9>(window, 0, 3) << 8) | bases<9>(window, 5, 4);
		return log2(consensus * donor_[rest]);
	}

	float consensus = acceptor_consensus_[bases<23>(window, 18, 2)];
	quint64 rest = (bases<23>(window, 0, 18) << 6) | bases<23>(window, 20, 3);
	// Preserve the original order of floating-point operations for exact output.
	float score = acceptor_[0][bases<21>(rest, 0, 7)];
	score *= acceptor_[1][bases<21>(rest, 7, 7)];
	score *= acceptor_[2][bases<21>(rest, 14, 7)];
	score *= acceptor_[3][bases<21>(rest, 4, 7)];
	score *= acceptor_[4][bases<21>(rest, 11, 7)];
	score /= acceptor_[5][bases<21>(rest, 4, 3)];
	score /= acceptor_[6][bases<21>(rest, 7, 4)];
	score /= acceptor_[7][bases<21>(rest, 11, 3)];
	score /= acceptor_[8][bases<21>(rest, 14, 4)];
	return log2(consensus * score);
}

float MaxEntScan::score(QByteArrayView window, Site site) const
{
	Q_ASSERT(window.size()==windowSize(site));
	return scoreWindow(encode(window), site);
}

QPair<float, int> MaxEntScan::maxScore(QByteArrayView context, Site site) const
{
	const int length = windowSize(site);
	// Each shift adds one base. scoreWindow only reads the last 'length' bases.
	quint64 window = encode(context.first(length));
	QPair<float, int> best(scoreWindow(window, site), 0);
	for (int i=length; i<context.size(); ++i)
	{
		window = (window << 2) | base_codes[static_cast<unsigned char>(context[i])];
		float current = scoreWindow(window, site);
		if (current>best.first) best = {current, i-length+1};
	}
	return best;
}
