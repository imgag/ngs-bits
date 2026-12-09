### VcfBreakMulti tool help
	VcfBreakMulti (2026_06-340-g63206adf)
	
	Breaks multi-allelic variants into several lines, making sure that allele-specific INFO/SAMPLE fields are still valid.
	
	Optional parameters:
	  -in <file>        Input VCF file. If unset, reads from STDIN.
	                    Default value: ''
	  -out <file>       Output VCF list. If unset, writes to STDOUT.
	                    Default value: ''
	  -no_errors        Ignore VCF format errors if possible.
	                    Default value: 'false'
	  -verbose          Writes ignored VCF format errors to stderr.
	                    Default value: 'false'
	
	Special parameters:
	  --help            Shows this help and exits.
	  --version         Prints version and exits.
	  --changelog       Prints changeloge and exits.
	  --tdx             Writes a Tool Definition Xml file. The file name is the application name with the suffix '.tdx'.
	  --settings [file] Settings override file (no other settings files are used).
	
### VcfBreakMulti changelog
	VcfBreakMulti 2026_06-340-g63206adf
	
	2026-12-09 Phased genotypes: other ALT alleles are set to the reference allele, e.g. '1|2' is split into '1|0' and '0|1' (before: '1|.' and '.|1').
	2026-12-09 Bugfix: genotypes with allele indices above 9 (e.g. '0|12' was split into '0|1' for ALT 1, 2 and 12).
	2025-10-20 Implemented support for FORMAT and INFO fields of type 'G'
	2024-11-21 Implemented handling of phased GT
	2018-10-18 Initial implementation.
[back to ngs-bits](https://github.com/imgag/ngs-bits)