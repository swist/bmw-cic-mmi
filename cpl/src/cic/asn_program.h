/* Whether this CIC runs one of the Asian programs (Second is CicHighAsn*): the car's navigation is Alpine's apnnav there.
 * 1 if dir (CIC_PROGRAM_DIR on the CIC) holds one. */
#ifndef ASN_PROGRAM_H
#define ASN_PROGRAM_H

#define CIC_PROGRAM_DIR "/usr/HBproject"

#ifdef __cplusplus
extern "C" {
#endif
int cic_asn_program(const char *dir);
/* The same from HmiMain's environment (LMGR_ASN=1, which BMW's layermanager client reads too), so only for code inside
 * HmiMain. It is right on every Asian CIC in the logs so far, while cic_asn_program() found nothing on any of them. */
int cic_asn_env(void);
#ifdef __cplusplus
}
#endif

#endif
