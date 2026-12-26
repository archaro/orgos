#!/usr/bin/env python3
"""Check/generate the one selected immutable kernel application catalogue."""
import argparse
import hashlib
import json
import struct
from pathlib import Path
import sys
sys.dont_write_bytecode=True
from application_manifest import application, catalogue, APPLICATIONS
from user_image import Elf, contract, inspect, check_inputs, embedding_sources, require
from catalogue_config import write


def sources(build, require_embedding=False):
  configuration=json.loads((build/'configuration.json').read_text())
  members=catalogue(configuration['catalogue'])
  require(configuration['members']==members,'stale catalogue membership/order')
  require(configuration['applications']=={n:application(n) for n in members},
          'stale catalogue application manifests')
  require(configuration['boot'] in ('console','none') and
          (configuration['boot']!='console' or 'console' in members), 'invalid boot policy')
  declarations=[];entries=[];placements=[];assertions=[]
  for name in members:
    output=build/'applications'/name
    spec=application(name)
    inputs=spec['USER_SOURCES']+spec['USER_SHARED_SOURCES']+spec['USER_RUNTIME_SOURCES']
    objects=[output/(source.removeprefix('userspace/')[:-2]+
             ('.S.o' if source.endswith('.S') else '.o')) for source in inputs]
    deps=[path.with_suffix('.d') for path in objects]
    stamps=[output/'commands'/n for n in ('c','memory','as','cpp','link')]
    provenance=check_inputs(objects,deps,output,name,stamps)
    elf=Elf(output/'application.unchecked.elf',2)
    payload,metadata=inspect(elf,contract(output/'application.ld'),spec['USER_ENTRY'][0])
    metadata['build_inputs']=provenance
    require((output/'application.elf').read_bytes()==elf.raw and
            (output/'application.bin').read_bytes()==payload and
            json.loads((output/'application.json').read_text())==metadata,
            'stale/invalid catalogue member '+name)
    expected=embedding_sources(metadata,output,name)
    for file,contents in expected.items():
      path=output/file
      require((not require_embedding and not path.exists()) or
              (path.exists() and path.read_text()==contents),
              'stale generated embedding '+name)
    symbol='__application_'+name
    declarations.append('extern const unsigned char '+symbol+'_start[], '+symbol+'_end[];')
    entries.append('  {.selector=APPLICATION_'+name.upper()+',.name="'+name+'",\n'+
        '    .payload_start='+symbol+'_start,.payload_end='+symbol+'_end,.image=\n'+
        '#include "applications/'+name+'/application.image.inc"\n  },')
    placements += ['. = ALIGN(4096);',symbol+'_start = .;',
                   'KEEP(*(.application.'+name+'))',symbol+'_end = .;']
    assertions += ['ASSERT(('+symbol+'_start & 4095) == 0, "Image alignment: '+name+'")',
        'ASSERT('+symbol+'_end - '+symbol+'_start == '+str(len(payload))+
        ', "Image extent: '+name+'")',
        'ASSERT('+symbol+'_end - '+symbol+'_start == '+symbol+'_immutable_bytes + '+
        symbol+'_template_bytes, "Image accounting: '+name+'")']
  for field in ('code','constants','template','immutable'):
    assertions.append('__applications_'+field+'_bytes = '+
        ' + '.join('__application_'+name+'_'+field+'_bytes' for name in members)+';')
  assertions.append('__applications_payload_bytes = '+
      ' + '.join('(__application_'+n+'_end - __application_'+n+'_start)' for n in members)+';')
  return {'application.catalogue.inc':'\n'.join(declarations)+
      '\nstatic const application_t catalogue[] = {\n'+'\n'.join(entries)+'\n};\n',
      'catalogue.payload.ld':'\n'.join(placements)+'\n',
      'catalogue.assert.ld':'\n'.join(assertions)+'\n'}


def digest(contents):
  return hashlib.sha256(contents.encode()).hexdigest()


def generated_receipt(build,products):
  configuration=json.loads((build/'configuration.json').read_text())
  inputs={'configuration.json':digest((build/'configuration.json').read_text())}
  for member in configuration['members']:
    name='applications/'+member+'/application.json'
    inputs[name]=digest((build/name).read_text())
  return {'inputs':inputs,'products':{n:digest(c) for n,c in products.items()}}


def check_previous(build):
  path=build/'catalogue.receipt.json'
  names=('application.catalogue.inc','catalogue.payload.ld','catalogue.assert.ld')
  if not path.exists():
    require(not any((build/n).exists() for n in names),
            'missing catalogue embedding receipt')
    return
  previous=json.loads(path.read_text())
  require(set(previous['products'])==set(names),'invalid catalogue embedding receipt')
  for name,value in previous['products'].items():
    require((build/name).exists() and digest((build/name).read_text())==value,
            'stale catalogue embedding '+name)


def check_linked(build,elf_path,raw_path=None):
  configuration=json.loads((build/'configuration.json').read_text())
  members=configuration['members']
  elf=Elf(elf_path,2)
  rodata=elf.named['.rodata']
  require(rodata[2]==2,'application storage is not read-only')
  contents=elf.contents(rodata)
  require(0x80000<elf.symbol('__image_phys_end')<=0x1000000,
          'linked physical reservation exceeds capacity')

  def read(address,size):
    offset=address-rodata[3]
    require(0<=offset and size<=len(contents)-offset,
            'linked catalogue/payload outside read-only storage')
    return contents[offset:offset+size]

  address,size,_,_=elf.symbols['catalogue']
  # Bound by application_image.h static assertions, not a runtime wire ABI.
  require(size==len(members)*256,'linked catalogue count/size mismatch')
  records=read(address,size)
  previous=elf.symbol('__application_storage_start')
  for index,name in enumerate(members):
    output=build/'applications'/name
    payload=(output/'application.bin').read_bytes()
    metadata=json.loads((output/'application.json').read_text())
    symbol='__application_'+name
    first,last=elf.symbol(symbol+'_start'),elf.symbol(symbol+'_end')
    require(first==(previous+4095)&~4095 and last-first==len(payload) and
            read(first,len(payload))==payload,'stale linked payload '+name)
    previous=last
    identity=hashlib.sha256(json.dumps(metadata,sort_keys=True,
        separators=(',',':')).encode()).digest()
    values=[metadata['entry']]
    for region in ('text','rodata'):
      r=metadata['regions'][region]
      values += [r[k] for k in ('start','end','mapping_end','capacity_end','payload_offset')]
      values.append(first+r['payload_offset'])
    data=metadata['regions']['data']
    values += [data['start'],data['file_size'],data['payload_offset'],
               first+data['payload_offset']]
    for region in (metadata['regions']['bss'],metadata['private_writable'],metadata['stack']):
      values += [region['start'],region['end']]
    values.append(len(payload))
    descriptor=struct.pack('<32s24Q',identity,*values)
    selector,name_pointer,start,end=struct.unpack_from('<I4xQQQ',records,index*256)
    require(selector==APPLICATIONS[name] and (start,end)==(first,last) and
            read(name_pointer,len(name)+1)==name.encode()+b'\0' and
            records[index*256+32:(index+1)*256]==descriptor,
            'stale linked canonical descriptor '+name)
    embedded=Elf(build/'kernel'/('application.'+name+'.o'),1)
    require(not embedded.segments and not any(s[1] in (4,9) for s in embedded.sections),
            'unexpected embedded-object relocations/segments')
    section=embedded.named.get('.application.'+name)
    require(section is not None and section[1]==1 and section[2]==2 and
            section[8]>=4096 and embedded.contents(section)==payload,
            'stale embedded object '+name)
    for section_name,section in embedded.named.items():
      if section[2]&2 and section[5]:
        require(section_name=='.application.'+name and section[2]==2 and
                embedded.contents(section)==payload,'stale embedded object '+name)
    for field,expected in [('code',metadata['regions']['text']['end']-metadata['regions']['text']['start']),
        ('constants',metadata['regions']['rodata']['end']-metadata['regions']['rodata']['start']),
        ('template',data['file_size']),('immutable',data['payload_offset'])]:
      require(embedded.symbol(symbol+'_'+field+'_bytes')==expected,
              'stale embedded accounting '+name)
  require(previous==elf.symbol('__application_storage_end'),'linked storage extent mismatch')
  for name in set(APPLICATIONS)-set(members):
    require('__application_'+name+'_start' not in elf.symbols,
            'unselected application in linked image')
  if raw_path is not None:
    ranges=[]
    for section in elf.sections:
      if not section[2]&2 or section[1]==8 or not section[5]:continue
      matches=[p for p in elf.segments if p[0]==1 and section[3]>=p[3] and
          section[3]+section[5]<=p[3]+p[5]]
      require(len(matches)==1,'raw image section/LOAD mismatch')
      p=matches[0];physical=p[4]+section[3]-p[3]
      ranges.append((physical,elf.contents(section)))
    first=min(a for a,_ in ranges);last=max(a+len(b) for a,b in ranges)
    require(first==0x80000 and last<=0x1000000,'raw firmware bounds')
    expected=bytearray(last-first)
    for address,data in ranges:expected[address-first:address-first+len(data)]=data
    require(Path(raw_path).read_bytes()==expected,'stale raw kernel image')


def main():
  parser=argparse.ArgumentParser()
  parser.add_argument('mode',choices=('check','generate','linked'))
  parser.add_argument('--build',required=True)
  parser.add_argument('--embedded',action='store_true')
  parser.add_argument('--elf')
  parser.add_argument('--raw')
  args=parser.parse_args();build=Path(args.build)
  try:
    products=sources(build,args.embedded or args.mode=='linked')
    check_previous(build)
    receipt=generated_receipt(build,products)
    if args.mode=='generate':
      for name,contents in products.items():write(build/name,contents)
      write(build/'catalogue.receipt.json',json.dumps(receipt,sort_keys=True)+'\n')
    elif args.embedded or args.mode=='linked':
      for name,contents in products.items():
        require((build/name).read_text()==contents,'stale catalogue embedding '+name)
      require(json.loads((build/'catalogue.receipt.json').read_text())==receipt,
              'stale catalogue input receipt')
    if args.mode=='linked':
      check_linked(build,Path(args.elf) if args.elf else build/'kernel8.elf',args.raw)
    print('Application catalogue: all selected members validated')
  except (ValueError,OSError,KeyError,struct.error) as error:parser.exit(1,str(error)+'\n')
if __name__=='__main__':main()
