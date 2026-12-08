/* Unit test for thread placement order on synthetic CPU topologies. */
#include "../src/miner/cpu.c"
#include <assert.h>
void applog(int level, const char *fmt, ...) { (void)level; (void)fmt; }
static void show(const char *name, cpu_topo_t *t, const char *expect)
{
	char buf[1024]; size_t pos = 0; int i;
	finish_topology(t);
	for (i = 0; i < t->ncpus; i++) pos += snprintf(buf + pos, sizeof(buf) - pos, "%s%d", i ? "," : "", t->order[i]);
	printf("%-40s %s\n  %s\n", name, strcmp(buf, expect) ? "FAIL" : "ok", buf);
	if (strcmp(buf, expect)) { printf("  expected %s\n", expect); exit(1); }
}
int main(void)
{
	static cpu_topo_t t; int i;
	/* Ryzen 9 7950X style: 16 cores, 2 CCDs, Linux numbers SMT siblings i and i+16 */
	memset(&t, 0, sizeof(t)); t.ncpus = 32; t.ncores = 16; t.ndomains = 2;
	for (i = 0; i < 32; i++) { t.cpu[i] = i; t.core[i] = i % 16; t.domain[i] = (i % 16) / 8; }
	show("2 CCD, 16C/32T, siblings i,i+16", &t,
	    "0,8,1,9,2,10,3,11,4,12,5,13,6,14,7,15,16,24,17,25,18,26,19,27,20,28,21,29,22,30,23,31");
	/* Intel style numbering: siblings adjacent (Windows order), 1 L3 */
	memset(&t, 0, sizeof(t)); t.ncpus = 8; t.ncores = 4; t.ndomains = 1;
	for (i = 0; i < 8; i++) { t.cpu[i] = i; t.core[i] = i / 2; t.domain[i] = 0; }
	show("4C/8T, siblings adjacent", &t, "0,2,4,6,1,3,5,7");
	/* hybrid: 2 P-cores with SMT (cpus 0-3) + 4 E-cores (4-7), one L3 */
	memset(&t, 0, sizeof(t)); t.ncpus = 8; t.ncores = 6; t.ndomains = 1;
	{ int core[8] = {0,0,1,1,2,3,4,5}; for (i = 0; i < 8; i++) { t.cpu[i] = i; t.core[i] = core[i]; } }
	show("hybrid 2P(SMT)+4E", &t, "0,2,4,5,6,7,1,3");
	/* --cores-only means -t ncores: first ncores entries are one per core */
	return 0;
}
