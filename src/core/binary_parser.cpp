#include "debugger/binary_parser.hpp"
#include <limits>
#include <stdexcept>
namespace debugger { namespace {
void ck(std::span<const std::uint8_t>b,std::uint64_t o,std::uint64_t n){if(o>b.size()||n>b.size()-o)throw std::runtime_error("Truncated/out-of-range executable structure");}
std::uint64_t rd(std::span<const std::uint8_t>b,std::uint64_t o,unsigned n,bool le=true){ck(b,o,n);std::uint64_t v=0;for(unsigned i=0;i<n;i++)v|=std::uint64_t(b[o+(le?i:n-1-i)])<<(8*i);return v;}
std::string str(std::span<const std::uint8_t>b,std::uint64_t o,std::size_t n){ck(b,o,n);std::string s;for(size_t i=0;i<n&&b[o+i];i++)s+=char(b[o+i]);return s;}
Architecture elfarch(std::uint64_t m){if(m==3)return Architecture::x86;if(m==62)return Architecture::x86_64;if(m==183)return Architecture::arm64;throw std::runtime_error("Unsupported ELF machine");}
void map(ParsedBinary&p){for(auto&s:p.sections)if(s.executable&&p.entry_point>=s.virtual_address&&p.entry_point-s.virtual_address<s.file_size){p.entry_file_offset=s.file_offset+p.entry_point-s.virtual_address;p.entry_point_mapped=true;return;}}
ParsedBinary elf(std::span<const std::uint8_t>b){
 ck(b,0,16);bool x=b[4]==2,le=b[5]==1;if((!x&&b[4]!=1)||(b[5]!=1&&b[5]!=2))throw std::runtime_error("Unsupported ELF class/endianness");
 ck(b,0,x?64:52);ParsedBinary p;p.format=BinaryFormat::elf;p.architecture=elfarch(rd(b,18,2,le));p.architecture_known=true;p.entry_point=rd(b,24,x?8:4,le);
 auto so=rd(b,x?40:32,x?8:4,le), es=rd(b,x?58:46,2,le), n=rd(b,x?60:48,2,le), ni=rd(b,x?62:50,2,le);
 if(!n)return p;auto min=x?64u:40u;if(es<min||ni>=n||n>100000||so>b.size()||n>(b.size()-so)/es)throw std::runtime_error("Invalid ELF section table");
 auto nh=so+ni*es, no=rd(b,nh+(x?24:16),x?8:4,le), ns=rd(b,nh+(x?32:20),x?8:4,le);ck(b,no,ns);
 for(std::uint64_t i=0;i<n;i++){auto h=so+i*es,ix=rd(b,h,4,le),fl=rd(b,h+8,x?8:4,le);if(fl&4){auto a=rd(b,h+(x?16:12),x?8:4,le),o=rd(b,h+(x?24:16),x?8:4,le),z=rd(b,h+(x?32:20),x?8:4,le);ck(b,o,z);p.sections.push_back({ix<ns?str(b,no+ix,ns-ix):"",o,z,a,true});}}
 map(p);return p;
}
ParsedBinary pe(std::span<const std::uint8_t>b){
 ck(b,0,64);if(rd(b,0,2)!=0x5a4d)throw std::runtime_error("Invalid DOS signature");auto h=rd(b,0x3c,4);ck(b,h,24);if(rd(b,h,4)!=0x4550)throw std::runtime_error("Invalid PE signature");
 auto m=rd(b,h+4,2),n=rd(b,h+6,2),os=rd(b,h+20,2),o=h+24;ck(b,o,os);auto magic=rd(b,o,2);bool x=magic==0x20b;if(!x&&magic!=0x10b)throw std::runtime_error("Unsupported PE optional header");
 ParsedBinary p;p.format=BinaryFormat::pe;if(m==0x14c)p.architecture=Architecture::x86;else if(m==0x8664)p.architecture=Architecture::x86_64;else if(m==0xaa64)p.architecture=Architecture::arm64;else throw std::runtime_error("Unsupported PE machine");p.architecture_known=true;
 auto ep=rd(b,o+16,4),base=rd(b,o+(x?24:28),x?8:4);if(base>UINT64_MAX-ep)throw std::runtime_error("PE address overflow");p.entry_point=base+ep;
 auto s=o+os;if(n>4096)throw std::runtime_error("Excessive PE section count");ck(b,s,n*40);
 for(std::uint64_t i=0;i<n;i++){auto q=s+i*40,flags=rd(b,q+36,4);if(flags&0x20000000){auto z=rd(b,q+16,4),off=rd(b,q+20,4),va=rd(b,q+12,4);ck(b,off,z);if(base>UINT64_MAX-va)throw std::runtime_error("PE section address overflow");p.sections.push_back({str(b,q,8),off,z,base+va,true});}}
 map(p);return p;
}
ParsedBinary macho(std::span<const std::uint8_t>b){
 ck(b,0,32);bool le=b[0]==0xcf;if(!le&&!(b[0]==0xfe&&b[1]==0xed&&b[2]==0xfa&&b[3]==0xcf))throw std::runtime_error("Only 64-bit thin Mach-O supported");
 auto cpu=rd(b,4,4,le),n=rd(b,16,4,le),sz=rd(b,20,4,le);ck(b,32,sz);ParsedBinary p;p.format=BinaryFormat::macho;
 if(cpu==0x01000007)p.architecture=Architecture::x86_64;else if(cpu==0x0100000c)p.architecture=Architecture::arm64;else throw std::runtime_error("Unsupported Mach-O CPU");p.architecture_known=true;
 std::uint64_t c=32;for(std::uint64_t i=0;i<n;i++){ck(b,c,8);auto cmd=rd(b,c,4,le),z=rd(b,c+4,4,le);if(z<8||c>32+sz||z>32+sz-c)throw std::runtime_error("Invalid Mach-O command bounds");ck(b,c,z);
 if(cmd==0x19){if(z<72)throw std::runtime_error("Truncated Mach-O segment");auto ns=rd(b,c+64,4,le);if(ns>(z-72)/80)throw std::runtime_error("Invalid Mach-O sections");for(std::uint64_t j=0;j<ns;j++){auto q=c+72+j*80,flags=rd(b,q+64,4,le),off=rd(b,q+48,4,le),len=rd(b,q+40,8,le);if((flags&0x80000000)||str(b,q,16)=="__text"){ck(b,off,len);p.sections.push_back({str(b,q+16,16)+","+str(b,q,16),off,len,rd(b,q+32,8,le),true});}}}
 if(cmd==0x80000028){auto eo=rd(b,c+8,8,le);for(auto&s:p.sections)if(eo>=s.file_offset&&eo-s.file_offset<s.file_size){p.entry_file_offset=eo;p.entry_point=s.virtual_address+eo-s.file_offset;p.entry_point_mapped=true;break;}}c+=z;}return p;
}}
ParsedBinary parse_binary(std::span<const std::uint8_t>b){if(b.size()>=4&&b[0]==0x7f&&b[1]=='E'&&b[2]=='L'&&b[3]=='F')return elf(b);if(b.size()>=2&&b[0]=='M'&&b[1]=='Z')return pe(b);if(b.size()>=4&&((b[0]==0xcf&&b[1]==0xfa&&b[2]==0xed&&b[3]==0xfe)||(b[0]==0xfe&&b[1]==0xed&&b[2]==0xfa&&b[3]==0xcf)))return macho(b);throw std::runtime_error("Unrecognized executable format");}
}