#ifndef CARICO_SHA256_HPP
#define CARICO_SHA256_HPP
#include"util.hpp"
#include<cstdint>
#include<cstring>

namespace carico{
struct Sha256{
	uint32_t s[8];
	uint64_t len;
	uint8_t buf[64];
	size_t buflen;
	Sha256(){reset();}
	void reset(){
		s[0]=0x6a09e667u;s[1]=0xbb67ae85u;s[2]=0x3c6ef372u;s[3]=0xa54ff53au;
		s[4]=0x510e527fu;s[5]=0x9b05688cu;s[6]=0x1f83d9abu;s[7]=0x5be0cd19u;
		len=0;buflen=0;
	}
	static uint32_t rotr(uint32_t x,uint32_t n){return (x>>n)|(x<<(32-n));}
	void block(const uint8_t* p){
		static const uint32_t K[64]={
			0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
			0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
			0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
			0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
			0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
			0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
			0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
			0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u};
		uint32_t w[64];
		for(int i=0;i<16;i++)
			w[i]=((uint32_t)p[i*4]<<24)|((uint32_t)p[i*4+1]<<16)|((uint32_t)p[i*4+2]<<8)|(uint32_t)p[i*4+3];
		for(int i=16;i<64;i++){
			uint32_t s0=rotr(w[i-15],7)^rotr(w[i-15],18)^(w[i-15]>>3);
			uint32_t s1=rotr(w[i-2],17)^rotr(w[i-2],19)^(w[i-2]>>10);
			w[i]=w[i-16]+s0+w[i-7]+s1;
		}
		uint32_t a=s[0],b=s[1],c=s[2],d=s[3],e=s[4],f=s[5],g=s[6],h=s[7];
		for(int i=0;i<64;i++){
			uint32_t S1=rotr(e,6)^rotr(e,11)^rotr(e,25);
			uint32_t ch=(e&f)^((~e)&g);
			uint32_t t1=h+S1+ch+K[i]+w[i];
			uint32_t S0=rotr(a,2)^rotr(a,13)^rotr(a,22);
			uint32_t maj=(a&b)^(a&c)^(b&c);
			uint32_t t2=S0+maj;
			h=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
		}
		s[0]+=a;s[1]+=b;s[2]+=c;s[3]+=d;s[4]+=e;s[5]+=f;s[6]+=g;s[7]+=h;
	}
	void update(const uint8_t* data,size_t n){
		len+=n;
		while(n>0){
			if(buflen==0&&n>=64){block(data);data+=64;n-=64;continue;}
			size_t take=64-buflen;if(take>n)take=n;
			memcpy(buf+buflen,data,take);buflen+=take;data+=take;n-=take;
			if(buflen==64){block(buf);buflen=0;}
		}
	}
	void final(uint8_t out[32]){
		uint64_t bits=len*8;
		uint8_t pad=0x80;update(&pad,1);
		uint8_t zero=0;while(buflen!=56)update(&zero,1);
		uint8_t lenb[8];
		for(int i=0;i<8;i++)lenb[i]=(uint8_t)(bits>>(56-i*8));
		update(lenb,8);
		for(int i=0;i<8;i++){
			out[i*4]=(uint8_t)(s[i]>>24);out[i*4+1]=(uint8_t)(s[i]>>16);
			out[i*4+2]=(uint8_t)(s[i]>>8);out[i*4+3]=(uint8_t)(s[i]);
		}
	}
};
// 计算文件 SHA-256，返回小写 hex。失败返回空串并设置 err。
static string sha256_file_hex(const string& path,string& err){
	FILE* f=fopen(path.c_str(),"rb");
	if(!f){err="cannot open file for hashing: "+path;return "";}
	Sha256 h;
	uint8_t buf[65536];
	size_t n;
	while((n=fread(buf,1,sizeof(buf),f))>0)h.update(buf,n);
	fclose(f);
	uint8_t out[32];h.final(out);
	static const char* hex="0123456789abcdef";
	string r;r.reserve(64);
	for(int i=0;i<32;i++){r+=hex[out[i]>>4];r+=hex[out[i]&0xf];}
	return r;
}
}

#endif