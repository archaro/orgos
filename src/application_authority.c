#include "application_authority.h"
#include "instance_authority.h"

static process_ref_t owners[APPLICATION_GRANT_COUNT];
static bool valid(application_grant_t grant) {
  return (unsigned int)grant < APPLICATION_GRANT_COUNT;
}
bool application_authority_grant(application_grant_t grant,process_ref_t process) {
  return valid(grant) && instance_authority_grant(&owners[grant],process);
}
void application_authority_revoke(application_grant_t grant,
    unsigned int slot,uint64_t instance) {
  if (valid(grant)) instance_authority_revoke(&owners[grant],slot,instance);
}
bool application_authority_authorized(application_grant_t grant,unsigned int slot) {
  return valid(grant) && instance_authority_authorized(&owners[grant],slot);
}
bool application_authority_held(application_grant_t grant,process_ref_t process) {
  return valid(grant) && instance_authority_held(&owners[grant],process);
}
void application_authority_step(void) {
  for (unsigned int n=0;n<APPLICATION_GRANT_COUNT;n++)
    instance_authority_reconcile(&owners[n]);
}
