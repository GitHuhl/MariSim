# awk -F'\t' -v tolerance=5 -f compare.awk baseline.tsv counts.tsv
# Prints every workload's instruction count against the baseline. Exit code 1 if one grew by
# more than `tolerance` percent, or if the two files don't list the same workloads.
FILENAME == ARGV[1] { base[$1] = $2; next }
{
	seen[$1] = 1
	if (!($1 in base)) {
		printf "NEW     %-28s %14d  (add it to baseline.tsv)\n", $1, $2
		bad = 1
		next
	}
	change = 100 * ($2 / base[$1] - 1)
	verdict = "ok"
	if (change > tolerance) {
		verdict = "SLOWER"
		bad = 1
	} else if (change < -tolerance) {
		verdict = "faster"
		faster = 1
	}
	printf "%-7s %-28s %14d  %+7.2f%%\n", verdict, $1, $2, change
}
END {
	for (name in base) {
		if (!(name in seen)) {
			printf "MISSING %s (no longer measured: remove it from baseline.tsv)\n", name
			bad = 1
		}
	}
	if (faster) print "Something got faster: update baseline.tsv to lock it in."
	if (bad) print "If this is intended, copy the new counts into baseline.tsv in the same commit."
	exit bad
}
