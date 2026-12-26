// Scope access tests the production validator without a firmware test setter.
#include <assert.h>
#include <stdio.h>
#include "../src/application_image.c"
bool kernel_pointer_physical(const void *p,size_t n,paddr_t *pa) {
  uintptr_t a=(uintptr_t)p,b=(uintptr_t)__application_storage_start;
  uintptr_t end=(uintptr_t)__application_storage_end;
  if (!n || a<b || a>=end || n>end-a) return false;
  *pa=0x100000+a-b;return true;
}
int main(void) {
  assert(!application_catalogue_count() && !application_catalogue_lookup(APPLICATION_CONSOLE));
#if APPLICATION_BUILD_COUNT == 2
  assert(!catalogue_valid(NULL,2) && !catalogue_valid(catalogue,0) &&
      !catalogue_valid(catalogue,1) && !catalogue_valid(catalogue,3));
  for (unsigned int n=0;n<15;n++) {
    application_t copy[2]={catalogue[0],catalogue[1]};
    switch(n) {
      case 0:copy[0].selector=0;break;
      case 1:copy[0].selector=copy[1].selector;break;
      case 2:copy[0].name=NULL;break;
      case 3:copy[0].name="unknown";break;
      case 4:copy[1].payload_start=copy[0].payload_start;break;
      case 5:copy[0].payload_start++;break;
      case 6:copy[0].payload_end=copy[0].payload_start;break;
      case 7:copy[1].payload_end++;break;
      case 8:copy[0].image.payload_size++;break;
      case 9:copy[0].image.constants.backing=copy[1].image.constants.backing;break;
      case 10:copy[0].image.data_template=copy[1].image.data_template;break;
      case 11:copy[0].image.bss.end=UINT64_MAX;break;
      case 12:copy[0].image.text.mapping_end+=4096;break;
      case 13:copy[1].image.entry=copy[1].image.text.end;break;
      case 14:copy[1].selector=(application_selector_t)99;break;
    }
    assert(!catalogue_valid(copy,2));
  }
#endif
  assert(application_catalogue_init() && !application_catalogue_init());
#if APPLICATION_BUILD_COUNT == 1
  const application_t *selected=application_catalogue_at(0);
  assert(application_catalogue_count()==1 && !application_catalogue_at(1));
  assert(selected && application_catalogue_lookup(selected->selector)==selected);
  assert(!application_catalogue_lookup(selected->selector==APPLICATION_CONSOLE ?
      APPLICATION_DIAGNOSTIC : APPLICATION_CONSOLE));
  application_image_t copy=selected->image;
  assert(application_image_descriptor_valid(selected,&copy));
  copy.entry+=4;
  assert(!application_image_descriptor_valid(selected,&copy));
  puts("Catalogue: valid singleton, missing selector and canonical descriptor PASS");
#else
  assert(application_catalogue_count()==2 && !application_catalogue_at(2));
  const application_t *first=application_catalogue_at(0),*second=application_catalogue_at(1);
  application_t forged=*first;
  assert(!application_catalogue_contains(&forged));
  assert(application_catalogue_lookup(first->selector)==first &&
      application_image_owner(&first->image)==first &&
      !application_catalogue_lookup((application_selector_t)99));
  application_image_t copy=first->image;
  assert(application_image_descriptor_valid(first,&copy));
  copy.entry+=4; // Still aligned executable content and an equal digest.
  assert(!application_image_descriptor_valid(first,&copy));
  copy=first->image;copy.text.backing=second->image.text.backing;
  assert(!application_image_descriptor_valid(first,&copy));
  assert(!application_image_valid(&copy) && !application_image_valid(NULL));
  puts("Catalogue: selectors/count/overlap/padding/extent/alignment/metadata/canonical-copy/identity PASS");
#endif
}
