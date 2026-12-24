#ifndef MIO_COMPILER_HPP
#define MIO_COMPILER_HPP
#include"token.hpp"
#include"lexer.hpp"
#include"parser.hpp"
#include"ast.hpp"
#include"semantic.hpp"
#include"llvm/IR/IRBuilder.h"
#include"llvm/IR/LLVMContext.h"
#include"llvm/IR/Module.h"
#include"llvm/IR/Verifier.h"
#include"llvm/IR/GlobalVariable.h"
#include"llvm/IR/Constants.h"
#include"llvm/IR/DerivedTypes.h"
#include"llvm/IR/Instructions.h"
#include"llvm/Support/Casting.h"
#include"llvm/IR/DataLayout.h"
#include"llvm/Target/TargetMachine.h"
#include"llvm/Target/TargetOptions.h"
#include"llvm-c/Target.h"
#include"llvm-c/TargetMachine.h"
#include"llvm-c/Core.h"
#include"llvm/Support/FileSystem.h"
#include"llvm/TargetParser/Host.h"
#include"llvm/TargetParser/Triple.h"
#include"llvm/Support/raw_ostream.h"
#include"llvm/Support/Program.h"
#include"llvm/Support/SHA256.h"
#include"llvm/Config/llvm-config.h"
#include"llvm/Passes/PassBuilder.h"
#include"llvm/Analysis/CGSCCPassManager.h"
#include"llvm/Analysis/LoopAnalysisManager.h"
#include"llvm/MC/TargetRegistry.h"
#include"llvm/Support/CodeGen.h"
#include"lld/Common/Driver.h"
LLD_HAS_DRIVER(coff);
LLD_HAS_DRIVER(elf);
LLD_HAS_DRIVER(macho);
#include<memory>
#include<vector>
#include<deque>
#include<string>
#include<cstdio>
#include<cstdlib>
#include<unordered_map>
#include<unordered_set>
#include<algorithm>
#include<fstream>
#include<sstream>
#include<iterator>
#include<sys/stat.h>
#ifdef _WIN32
#undef VOID
#endif
extern int g_error_count;
using std::string;
class Compiler{
	llvm::LLVMContext ctx;
	std::unique_ptr<llvm::Module> mod;
	llvm::IRBuilder<> b;
	llvm::Function* curFn;
	llvm::BasicBlock* curBB;
	llvm::AllocaInst* thisAlloca;
	string currentClassName;
	string currentNamespace;
	std::unordered_set<string> importedNamespaces;
	std::unordered_map<string,string> namespaceMembers;
	std::vector<llvm::BasicBlock*>breakStack;
	std::vector<llvm::BasicBlock*>continueStack;
	std::vector<size_t>breakCleanupStack;
	std::vector<size_t>continueCleanupStack;
	std::unordered_map<string,llvm::BasicBlock*>labelMap;
	std::unordered_map<string,llvm::AllocaInst*>locals;
	std::unordered_map<string,MioType*>localMioTypes;
	std::unordered_map<string,llvm::StructType*>classTypes;
	std::unordered_map<string,std::unordered_map<string,unsigned>>classFieldIdx;
	std::unordered_map<string,std::unordered_map<string,MioType*>>classFieldTypes;
	std::unordered_map<string,llvm::Function*>funcDecls;
	std::unordered_map<string,llvm::GlobalVariable*>stringGlobals;
	std::unordered_map<string,llvm::GlobalVariable*>globalVars;
	std::unordered_set<string>enumNames;
	std::unordered_set<string>unionNames;
	std::unordered_map<string,string>enumVariantMap;
	std::unordered_map<string,int>enumVariantValues;
	std::unordered_map<string,string>classBaseMap;
	std::unordered_map<string,string>classDestructorMap;
	std::unordered_map<string,llvm::StructType*>classVTableTypes;
	std::unordered_map<string,llvm::GlobalVariable*>classVTableGlobals;
	std::unordered_map<string,std::vector<string>>classVTableOrder;
	std::unordered_map<string,std::vector<llvm::FunctionType*>>classVTableFuncTypes;
	std::vector<std::pair<string,llvm::AllocaInst*>>cleanupStack;
	std::unordered_map<string,AstNode*>funcDefMap;
	std::unordered_set<string>forwardDeclaredClasses;
	std::vector<std::pair<int,llvm::Function*>>globalCtors;
	int optLevel;
	string modName;
	string filename;
	int stringCounter;
	SemanticAnalyzer* semantic;
	
	llvm::Type* convertType(MioType* mt,AstNode* errCtx=nullptr){
		if(!mt)return llvm::Type::getVoidTy(ctx);
		switch(mt->kind){
			case MioTypeKind::VOID:	return llvm::Type::getVoidTy(ctx);
			case MioTypeKind::I8:	return llvm::Type::getInt8Ty(ctx);
			case MioTypeKind::I16:	return llvm::Type::getInt16Ty(ctx);
			case MioTypeKind::I32:	return llvm::Type::getInt32Ty(ctx);
			case MioTypeKind::I64:	return llvm::Type::getInt64Ty(ctx);
			case MioTypeKind::I128:	return llvm::Type::getInt128Ty(ctx);
			case MioTypeKind::U8:	return llvm::Type::getInt8Ty(ctx);
			case MioTypeKind::U16:	return llvm::Type::getInt16Ty(ctx);
			case MioTypeKind::U32:	return llvm::Type::getInt32Ty(ctx);
			case MioTypeKind::U64:	return llvm::Type::getInt64Ty(ctx);
			case MioTypeKind::U128:	return llvm::Type::getInt128Ty(ctx);
			case MioTypeKind::USIZE:	return llvm::Type::getInt64Ty(ctx);
			case MioTypeKind::ISIZE:	return llvm::Type::getInt64Ty(ctx);
			case MioTypeKind::F32:	return llvm::Type::getFloatTy(ctx);
			case MioTypeKind::F64:	return llvm::Type::getDoubleTy(ctx);
			case MioTypeKind::BOOL:	return llvm::Type::getInt1Ty(ctx);
			case MioTypeKind::CHAR:	return llvm::Type::getInt8Ty(ctx);
			case MioTypeKind::POINTER:
				return llvm::PointerType::get(ctx,0);
			case MioTypeKind::REFERENCE:
			case MioTypeKind::RVALUE_REFERENCE:
				return convertType(mt->base_type,errCtx);
			case MioTypeKind::ARRAY:{
					llvm::Type* elem=convertType(mt->base_type,errCtx);
					if(mt->array_size>0)
						return llvm::ArrayType::get(elem,(unsigned)mt->array_size);
					return llvm::PointerType::get(ctx,0);
				}
			case MioTypeKind::CLASS:{
				if(!mt->name.empty()){
					if(mt->name.find('$')!=string::npos){
						auto cit0=classTypes.find(mt->name);
						if(cit0!=classTypes.end())
							return cit0->second;
						if(classTypes.count(mt->name))
							return classTypes[mt->name];
						return llvm::StructType::create(ctx,mt->name);
					}
					if(!mt->param_types.empty()||!mt->value_args.empty()){
						string instName=mt->name+"$";
						{
							size_t ti=0,vi=0;bool firstArg=true;
							auto app=[&](const string& s){
								if(!firstArg)instName+=",";
								instName+=s;
								firstArg=false;
							};
							if(mt->arg_order.empty()){
								for(auto* pt:mt->param_types)app(mio_type_str(pt));
								for(auto* va:mt->value_args)app(ast_value_str(va));
							}else{
								for(char c:mt->arg_order){
									if(c=='T'){
										if(ti<mt->param_types.size())app(mio_type_str(mt->param_types[ti]));
										ti++;
									}else{
										if(vi<mt->value_args.size())app(ast_value_str(mt->value_args[vi]));
										vi++;
									}
								}
							}
						}
						instName+="$";
						auto cit=classTypes.find(instName);
						if(cit!=classTypes.end())
							return cit->second;
						if(classTypes.count(instName))
							return classTypes[instName];
						llvm::StructType* fwdSt=llvm::StructType::create(ctx,instName);
						classTypes[instName]=fwdSt;
						forwardDeclaredClasses.insert(instName);
						return fwdSt;
					}
					
					llvm::StructType* st=findStructType(mt->name);
					if(st)return st;
					if(semantic){
						string name_copy=mt->name;
						MioType* aliased=semantic->resolveTypeAlias(name_copy);
						if(aliased){
							thread_local std::unordered_set<string> convStack;
							if(convStack.count(name_copy)){
								return llvm::PointerType::get(ctx,0);
							}
							convStack.insert(name_copy);
							llvm::Type* result=convertType(aliased,errCtx);
							convStack.erase(name_copy);
							return result;
						}
						if(semantic->isEnumName(name_copy)){
							return llvm::Type::getInt32Ty(ctx);
						}
						if(semantic->isUnionName(name_copy))
							return llvm::StructType::create(ctx,name_copy);
					}
					{
						string fwdName=mangleName(mt->name);
						if(classTypes.count(fwdName))
							return classTypes[fwdName];
						llvm::StructType* fwdSt=llvm::StructType::create(ctx,fwdName);
						classTypes[fwdName]=fwdSt;
						forwardDeclaredClasses.insert(fwdName);
						return fwdSt;
					}
				}
				return llvm::StructType::create(ctx,"");
			}
			case MioTypeKind::ENUM:
				return llvm::Type::getInt32Ty(ctx);
			case MioTypeKind::UNION:{
				if(!mt->name.empty()){
					llvm::StructType* st=findStructType(mt->name);
					if(st)return st;
				}
				return llvm::StructType::create(ctx,mt->name.empty()?"":mt->name);
			}
			case MioTypeKind::FUNC:{
				llvm::Type* ret=convertType(mt->base_type,errCtx);
				std::vector<llvm::Type*> params;
				for(auto* p:mt->param_types)params.push_back(convertType(p,errCtx));
				return llvm::FunctionType::get(ret,params,false);
			}
		}
		error("internal error: unknown type kind "+std::to_string((int)mt->kind)+" in code generation");
		return llvm::Type::getVoidTy(ctx);
	}
	llvm::Type* resolveExprType(AstNode* node){
		if(!node)return llvm::Type::getVoidTy(ctx);
		if(node->type)return convertType(node->type);
		switch(node->kind){
			case AstNodeKind::INT_LIT:	return llvm::Type::getInt64Ty(ctx);
			case AstNodeKind::FLOAT_LIT:return llvm::Type::getDoubleTy(ctx);
			case AstNodeKind::BOOL_LIT:	return llvm::Type::getInt1Ty(ctx);
			case AstNodeKind::CHAR_LIT:	return llvm::Type::getInt8Ty(ctx);
			case AstNodeKind::STRING_LIT:return llvm::PointerType::get(ctx,0);
			case AstNodeKind::IDENT_EXPR:{
				string name=node->ident.name;
				string ns=node->ident.namespace_name;
				if(ns=="::"){
					auto git=globalVars.find(name);
					if(git!=globalVars.end())
						return git->second->getValueType();
					error(node->line,node->col,"internal error: undefined global variable '"+name+"'");
					return llvm::Type::getVoidTy(ctx);
				}
				if(ns.empty()){
					auto it=locals.find(name);
					if(it!=locals.end()){
						auto mit=localMioTypes.find(name);
						if(mit!=localMioTypes.end()&&(mit->second->kind==MioTypeKind::REFERENCE||mit->second->kind==MioTypeKind::RVALUE_REFERENCE)){
							return convertType(mit->second->base_type);
						}
						return it->second->getAllocatedType();
					}
				}
				string fullName=resolveNamespaceName(name,ns);
				auto it=locals.find(fullName);
				if(it!=locals.end()){
					auto mit=localMioTypes.find(fullName);
					if(mit!=localMioTypes.end()&&(mit->second->kind==MioTypeKind::REFERENCE||mit->second->kind==MioTypeKind::RVALUE_REFERENCE)){
						return convertType(mit->second->base_type);
					}
					return it->second->getAllocatedType();
				}
				auto git=globalVars.find(fullName);
				if(git!=globalVars.end())
					return git->second->getValueType();
				llvm::GlobalVariable* gv=nullptr;
				string foundName=findInImportedNs(name,globalVars,gv);
				if(!foundName.empty())
					return gv->getValueType();
				error(node->line,node->col,"internal error: cannot resolve type for identifier '"+name+"'");
				return llvm::Type::getVoidTy(ctx);
			}
			case AstNodeKind::BINARY_EXPR:{
				llvm::Type* lt=resolveExprType(node->binary.left);
				llvm::Type* rt=resolveExprType(node->binary.right);
				if(lt->isDoubleTy()||rt->isDoubleTy())return llvm::Type::getDoubleTy(ctx);
				if(lt->isFloatTy()||rt->isFloatTy())return llvm::Type::getFloatTy(ctx);
				return lt;
			}
			case AstNodeKind::UNARY_EXPR:{
				if(node->unary.op==TOK_STAR){
					MioType* operandMio=resolveExprMioType(node->unary.operand);
					if(operandMio&&operandMio->kind==MioTypeKind::POINTER&&operandMio->base_type)
						return convertType(operandMio->base_type);
				}
				return resolveExprType(node->unary.operand);
			}
			case AstNodeKind::CALL_EXPR:
				if(node->type)return convertType(node->type);
				error(node->line,node->col,"internal error: cannot resolve type for call expression");
				return llvm::Type::getVoidTy(ctx);
			case AstNodeKind::INDEX_EXPR:{
				if(node->type)return convertType(node->type);
				MioType* baseMio=resolveExprMioType(node->index_expr.base);
				if(baseMio){
					if(baseMio->kind==MioTypeKind::ARRAY&&baseMio->base_type)
						return convertType(baseMio->base_type);
					if(baseMio->kind==MioTypeKind::POINTER&&baseMio->base_type)
						return convertType(baseMio->base_type);
				}
				error(node->line,node->col,"internal error: cannot resolve type for index expression");
				return llvm::Type::getVoidTy(ctx);
			}
			case AstNodeKind::CAST_EXPR:
				if(node->cast_expr.target_type)return convertType(node->cast_expr.target_type);
				error(node->line,node->col,"internal error: cannot resolve type for cast expression");
				return llvm::Type::getVoidTy(ctx);
			case AstNodeKind::MEMBER_EXPR:{
				if(node->type)return convertType(node->type);
				string sn;
				if(node->member.base->type){
					if(node->member.base->type->kind==MioTypeKind::POINTER&&node->member.base->type->base_type){
						MioType* inner=node->member.base->type->base_type;
						if(!inner->name.empty())
							sn=inner->name;
						else if(inner->kind==MioTypeKind::POINTER&&inner->base_type&&!inner->base_type->name.empty())
							sn=inner->base_type->name;
					}else if(!node->member.base->type->name.empty())
						sn=node->member.base->type->name;
				}
				if(sn.empty()&&node->member.base->kind==AstNodeKind::IDENT_EXPR){
					if(node->member.base->ident.name=="this"&&!currentClassName.empty())
						sn=currentClassName;
					else{
						auto mit=localMioTypes.find(node->member.base->ident.name);
						if(mit!=localMioTypes.end()&&mit->second){
							if(mit->second->kind==MioTypeKind::CLASS||mit->second->kind==MioTypeKind::UNION)
								sn=mit->second->name;
							else if(mit->second->kind==MioTypeKind::POINTER&&mit->second->base_type&&(mit->second->base_type->kind==MioTypeKind::CLASS||mit->second->base_type->kind==MioTypeKind::UNION))
								sn=mit->second->base_type->name;
						}
					}
				}
				if(sn.empty()&&node->member.base->kind==AstNodeKind::MEMBER_EXPR){
					llvm::Type* baseTy=resolveExprType(node->member.base);
					if(baseTy){
						for(auto& [n,t]:classTypes){
							if(t==baseTy){sn=n;break;}
						}
					}
				}
				if(!sn.empty()&&classFieldIdx.count(sn)){
					auto mit=classFieldIdx[sn].find(node->member.member);
					if(mit!=classFieldIdx[sn].end()){
						if(unionNames.count(sn)){
							auto ftit=classFieldTypes.find(sn);
							if(ftit!=classFieldTypes.end()){
								auto fti=ftit->second.find(node->member.member);
								if(fti!=ftit->second.end()){
									return convertType(fti->second);
								}
							}
							error(node->line,node->col,"internal error: union field type not found for '"+node->member.member+"'");
							return llvm::Type::getVoidTy(ctx);
						}
						auto sit=classTypes.find(sn);
						if(sit!=classTypes.end()){
							unsigned idx=mit->second;
							return sit->second->getElementType(idx);
						}
					}
				}
				if(!sn.empty()){
					error(node->line,node->col,"internal error: field '"+node->member.member+"' not found in class '"+sn+"'");
				}else{
					error(node->line,node->col,"internal error: cannot resolve type for member access '"+node->member.member+"'");
				}
				return llvm::Type::getVoidTy(ctx);
			}
			case AstNodeKind::LITERAL_OP_EXPR:
				if(node->type)return convertType(node->type);
				return llvm::Type::getVoidTy(ctx);
			default:
				error(node->line,node->col,"internal error: cannot resolve type for expression kind "+std::to_string((int)node->kind));
				return llvm::Type::getVoidTy(ctx);
		}
	}
	llvm::AllocaInst* createEntryAlloca(llvm::Function* fn,const string& name,llvm::Type* ty){
		llvm::IRBuilder<> tmp(&fn->getEntryBlock(),fn->getEntryBlock().begin());
		return tmp.CreateAlloca(ty,nullptr,name);
	}
	bool isUnsignedMioType(const MioType* type)const{
		while(type&&(type->kind==MioTypeKind::REFERENCE||type->kind==MioTypeKind::RVALUE_REFERENCE))
			type=type->base_type;
		if(!type)return false;
		switch(type->kind){
			case MioTypeKind::U8:
			case MioTypeKind::U16:
			case MioTypeKind::U32:
			case MioTypeKind::U64:
			case MioTypeKind::U128:
			case MioTypeKind::USIZE:
			case MioTypeKind::BOOL:
				return true;
			default:
				return false;
		}
	}
	bool isUnsignedExpr(const AstNode* expr)const{
		return expr&&isUnsignedMioType(expr->type);
	}
	llvm::Value* genCastValue(llvm::Value* val,llvm::Type* targetTy,AstNode* sourceExpr=nullptr){
		if(!val||!targetTy)return val;
		llvm::Type* srcTy=val->getType();
		if(srcTy==targetTy)return val;
		if(targetTy->isIntegerTy()&&srcTy->isIntegerTy()){
			if(targetTy->getIntegerBitWidth()>srcTy->getIntegerBitWidth()){
				if(isUnsignedExpr(sourceExpr))return b.CreateZExt(val,targetTy);
				return b.CreateSExt(val,targetTy);
			}
			return b.CreateTrunc(val,targetTy);
		}
		if(targetTy->isFloatingPointTy()&&srcTy->isIntegerTy()){
			if(srcTy->getIntegerBitWidth()==1)
				return b.CreateUIToFP(val,targetTy);
			return b.CreateSIToFP(val,targetTy);
		}
		if(targetTy->isIntegerTy()&&srcTy->isFloatingPointTy()){
			if(targetTy->getIntegerBitWidth()==1)
				return b.CreateFPToUI(val,targetTy);
			return b.CreateFPToSI(val,targetTy);
		}
		if(targetTy->isFloatingPointTy()&&srcTy->isFloatingPointTy()){
			if(targetTy->getScalarSizeInBits()>srcTy->getScalarSizeInBits())
				return b.CreateFPExt(val,targetTy);
			return b.CreateFPTrunc(val,targetTy);
		}
		if(targetTy->isPointerTy()&&srcTy->isPointerTy())
			return b.CreateBitCast(val,targetTy);
		if(targetTy->isPointerTy()&&srcTy->isIntegerTy())
			return b.CreateIntToPtr(val,targetTy);
		if(targetTy->isIntegerTy()&&srcTy->isPointerTy())
			return b.CreatePtrToInt(val,targetTy);
		return val;
	}
	llvm::Value* genCond(AstNode* node){
		llvm::Value* v=genExpr(node);
		if(!v)return llvm::ConstantInt::getFalse(ctx);
		if(v->getType()->isIntegerTy(1))return v;
		if(v->getType()->isIntegerTy())
			return b.CreateICmpNE(v,llvm::ConstantInt::get(v->getType(),0));
		if(v->getType()->isFloatingPointTy())
			return b.CreateFCmpONE(v,llvm::ConstantFP::get(v->getType(),0.0));
		return b.CreateIsNotNull(v);
	}
	llvm::Constant* genStringConst(const string& str){
		auto it=stringGlobals.find(str);
		if(it!=stringGlobals.end())return it->second;
		auto* charTy=llvm::Type::getInt8Ty(ctx);
		auto* strTy=llvm::ArrayType::get(charTy,str.size()+1);
		std::vector<llvm::Constant*> chars;
		for(char c:str)chars.push_back(llvm::ConstantInt::get(charTy,(unsigned char)c));
		chars.push_back(llvm::ConstantInt::get(charTy,0));
		auto* init=llvm::ConstantArray::get(strTy,chars);
		string name=".str."+std::to_string(stringCounter++);
		auto* gv=new llvm::GlobalVariable(*mod,strTy,true,llvm::GlobalValue::PrivateLinkage,init,name);
		gv->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
		gv->setAlignment(llvm::Align(1));
		stringGlobals[str]=gv;
		return gv;
	}
	llvm::Constant* genConstExpr(AstNode* expr){
		switch(expr->kind){
			case AstNodeKind::INT_LIT:
				return llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),expr->int_lit.value);
			case AstNodeKind::FLOAT_LIT:
				return llvm::ConstantFP::get(llvm::Type::getDoubleTy(ctx),expr->float_lit.value);
			case AstNodeKind::BOOL_LIT:
				return llvm::ConstantInt::get(llvm::Type::getInt1Ty(ctx),expr->bool_lit.value?1:0);
			case AstNodeKind::CHAR_LIT:
				return llvm::ConstantInt::get(llvm::Type::getInt8Ty(ctx),(unsigned char)expr->char_lit.value);
			case AstNodeKind::STRING_LIT:
				return genStringConst(expr->string_lit.value);
			case AstNodeKind::UNARY_EXPR:{
				llvm::Constant* c=genConstExpr(expr->unary.operand);
				if(!c)return nullptr;
				if(expr->unary.op==TOK_MINUS){
					if(auto* fp=llvm::dyn_cast<llvm::ConstantFP>(c))
						return llvm::ConstantFP::get(fp->getType(),-fp->getValueAPF().convertToDouble());
					if(auto* ci=llvm::dyn_cast<llvm::ConstantInt>(c))
						return llvm::ConstantInt::get(ci->getType(),-ci->getSExtValue());
				}
				return nullptr;
			}
			default:
				return nullptr;
		}
	}
	string resolveClassName(const string& name){
		if(name.find("::")!=string::npos){
			if(classTypes.count(name)>0||classFieldIdx.count(name)>0)return name;
			return name;
		}
		if(!currentClassName.empty()){
			string full=currentClassName+"::"+name;
			if(classTypes.count(full)>0||classFieldIdx.count(full)>0)return full;
			size_t dollarPos=currentClassName.find("$");
			size_t searchEnd=(dollarPos!=string::npos)?dollarPos:currentClassName.size();
			size_t pos=currentClassName.rfind("::",searchEnd-1);
			string shortCurrent=(pos!=string::npos)?currentClassName.substr(pos+2):currentClassName.substr(0,searchEnd);
			if(name==shortCurrent&&(classTypes.count(currentClassName)>0||classFieldIdx.count(currentClassName)>0))
				return currentClassName;
			auto bdPos=shortCurrent.find("$");
			if(bdPos!=std::string::npos){
				std::string baseShort=shortCurrent.substr(0,bdPos);
				if(name==baseShort&&(classTypes.count(currentClassName)>0||classFieldIdx.count(currentClassName)>0))
					return currentClassName;
			}
		}
		if(!currentNamespace.empty()){
			string full=currentNamespace+"::"+name;
			if(classTypes.count(full)>0||classFieldIdx.count(full)>0)return full;
		}
		for(auto& impNs:importedNamespaces){
			string full=impNs+"::"+name;
			if(classTypes.count(full)>0||classFieldIdx.count(full)>0)return full;
		}
		return name;
	}
	void resolveMioTypeNames(MioType* mt){
		if(!mt)return;
		if((mt->kind==MioTypeKind::CLASS||mt->kind==MioTypeKind::UNION)&&!mt->name.empty()){
			mt->name=resolveClassName(mt->name);
		}
		if(mt->base_type)resolveMioTypeNames(mt->base_type);
		for(auto* p:mt->param_types)resolveMioTypeNames(p);
	}
	string mangleName(const string& name){
		if(name.find("::")!=string::npos)return name;
		if(currentNamespace.empty())return name;
		return currentNamespace+"::"+name;
	}
	string resolveNamespaceName(const string& name,const string& explicitNs){
		if(explicitNs=="::")return name;
		if(!explicitNs.empty())return explicitNs+"::"+name;
		if(!currentNamespace.empty()){
			string fullName=currentNamespace+"::"+name;
			return fullName;
		}
		return name;
	}
	template<typename T>
	string findInImportedNs(const string& name,const std::unordered_map<string,T>& map,T& outResult){
		for(auto& impNs:importedNamespaces){
			string fullName=impNs+"::"+name;
			auto it=map.find(fullName);
			if(it!=map.end()){
				outResult=it->second;
				return fullName;
			}
		}
		return "";
	}
	llvm::StructType* findStructType(const string& name){
		if(name.empty())return nullptr;
		if(name.find("::")!=string::npos){
			auto it=classTypes.find(name);
			if(it!=classTypes.end())return it->second;
			return nullptr;
		}
		auto it=classTypes.find(name);
		if(it!=classTypes.end())return it->second;
		if(!currentNamespace.empty()){
			string fullName=currentNamespace+"::"+name;
			it=classTypes.find(fullName);
			if(it!=classTypes.end())return it->second;
		}
		for(auto& impNs:importedNamespaces){
			string fullName=impNs+"::"+name;
			it=classTypes.find(fullName);
			if(it!=classTypes.end())return it->second;
		}
		return nullptr;
	}
	void declareAll(AstNode* node){
		if(!node)return;
		switch(node->kind){
			case AstNodeKind::CLASS_DEF:{
				setupClassFields(node);
				string mangled=mangleName(node->class_def.name);
				for(auto* m:node->class_def.methods){
					if(m->kind==AstNodeKind::FUNC_DEF){
						registerClassMethod(m,mangled);
					}
				}
				for(auto* ctor:node->class_def.constructors){
					registerClassMethod(ctor,mangled);
				}
				if(node->class_def.destructor){
					registerClassMethod(node->class_def.destructor,mangled);
				}
				string savedNs=currentNamespace;
				for(auto* nc:node->class_def.nested_classes){
					declareAll(nc);
				}
				currentNamespace=savedNs;
				break;
			}
			case AstNodeKind::UNION_DEF:
				genUnionDef(node);
				break;
			case AstNodeKind::ENUM_DEF:
				genEnumDef(node);
				break;
			case AstNodeKind::FUNC_DEF:
				declareFunc(node);
				break;
			case AstNodeKind::BLOCK:
				for(auto* stmt:node->block.stmts)
					declareAll(stmt);
				break;
			case AstNodeKind::NAMESPACE_DEF:{
				string savedNs=currentNamespace;
				if(!currentNamespace.empty())
					currentNamespace=currentNamespace+"::"+node->namespace_def.name;
				else
					currentNamespace=node->namespace_def.name;
				for(auto* decl:node->namespace_def.body)
					declareAll(decl);
				currentNamespace=savedNs;
				break;
			}
			case AstNodeKind::IMPORT:
				break;
			default:break;
		}
	}
	void genBodies(AstNode* node){
		if(!node)return;
		switch(node->kind){
			case AstNodeKind::CLASS_DEF:{
				genClassMethods(node);
				string savedNs=currentNamespace;
				for(auto* nc:node->class_def.nested_classes)
					genBodies(nc);
				currentNamespace=savedNs;
				break;
			}
			case AstNodeKind::FUNC_DEF:
				genFuncBody(node);
				break;
			case AstNodeKind::VAR_DECL:
			case AstNodeKind::CONST_DECL:
				genGlobalVar(node);
				break;
			case AstNodeKind::BLOCK:
				for(auto* stmt:node->block.stmts)
					genBodies(stmt);
				break;
			case AstNodeKind::NAMESPACE_DEF:{
				string savedNs=currentNamespace;
				if(!currentNamespace.empty())
					currentNamespace=currentNamespace+"::"+node->namespace_def.name;
				else
					currentNamespace=node->namespace_def.name;
				for(auto* decl:node->namespace_def.body)
					genBodies(decl);
				currentNamespace=savedNs;
				break;
			}
			case AstNodeKind::IMPORT:
				break;
			default:break;
		}
	}
	void genProgram(AstNode* prog){
		for(auto* node:prog->program.nodes)
			declareAll(node);
		for(auto* node:prog->program.nodes)
			genBodies(node);
	}
	MioType* resolveExprMioType(AstNode* node){
		if(!node)return nullptr;
		if(node->type){
			MioType* t=node->type;
			while(t&&t->kind==MioTypeKind::REFERENCE){
				t=t->base_type;
			}
			return t;
		}
		switch(node->kind){
			case AstNodeKind::UNARY_EXPR:
				if(node->unary.op==TOK_BIT_AND){
					MioType* inner=resolveExprMioType(node->unary.operand);
					return inner?mio_type_new_pointer(inner):nullptr;
				}
				if(node->unary.op==TOK_STAR){
					MioType* inner=resolveExprMioType(node->unary.operand);
					if(inner&&inner->kind==MioTypeKind::POINTER)return inner->base_type;
					if(inner&&inner->kind==MioTypeKind::REFERENCE)return inner->base_type;
					error(node->line,node->col,"internal error: cannot dereference non-pointer type in code generation");
					return nullptr;
				}
				return resolveExprMioType(node->unary.operand);
			case AstNodeKind::INDEX_EXPR:{
			MioType* baseMio=resolveExprMioType(node->index_expr.base);
			if(!baseMio){
				error(node->line,node->col,"internal error: cannot resolve base type for index expression");
				return nullptr;
			}
			if(baseMio->kind==MioTypeKind::POINTER&&baseMio->base_type)
				return mio_type_clone(baseMio->base_type);
			if(baseMio->kind==MioTypeKind::ARRAY&&baseMio->base_type)
				return mio_type_clone(baseMio->base_type);
			error(node->line,node->col,"internal error: index expression base is not array or pointer");
			return nullptr;
		}
			case AstNodeKind::INT_LIT:	return mio_type_new(MioTypeKind::I32);
			case AstNodeKind::FLOAT_LIT:return mio_type_new(MioTypeKind::F64);
			case AstNodeKind::BOOL_LIT:	return mio_type_new(MioTypeKind::BOOL);
			case AstNodeKind::CHAR_LIT:	return mio_type_new(MioTypeKind::CHAR);
			case AstNodeKind::MEMBER_EXPR:{
				string className;
				if(node->member.base->type&&!node->member.base->type->name.empty()){
					className=node->member.base->type->name;
					if(node->member.base->type->kind==MioTypeKind::POINTER&&node->member.base->type->base_type&&!node->member.base->type->base_type->name.empty())
						className=node->member.base->type->base_type->name;
				}else if(node->member.base->kind==AstNodeKind::IDENT_EXPR){
					if(node->member.base->ident.name=="this"&&!currentClassName.empty()){
						className=currentClassName;
					}else{
						auto mit=localMioTypes.find(node->member.base->ident.name);
						if(mit!=localMioTypes.end()&&mit->second){
							if(mit->second->kind==MioTypeKind::CLASS||mit->second->kind==MioTypeKind::UNION)
								className=mit->second->name;
							else if(mit->second->kind==MioTypeKind::POINTER&&mit->second->base_type&&(mit->second->base_type->kind==MioTypeKind::CLASS||mit->second->base_type->kind==MioTypeKind::UNION))
								className=mit->second->base_type->name;
						}
					}
				}
				if(!className.empty()&&classFieldIdx.count(className)){
					auto fit=classFieldIdx.find(className);
					auto fi=fit->second.find(node->member.member);
					if(fi!=fit->second.end()){
						auto ftit=classFieldTypes.find(className);
						if(ftit!=classFieldTypes.end()){
							auto fti=ftit->second.find(node->member.member);
							if(fti!=ftit->second.end()){
								return mio_type_clone(fti->second);
							}
						}
					}
				}
				if(node->member.base->kind==AstNodeKind::IDENT_EXPR){
					string baseName=node->member.base->ident.name;
					if(!node->member.base->ident.namespace_name.empty()&&node->member.base->ident.namespace_name!="::")
						baseName=node->member.base->ident.namespace_name+"::"+baseName;
					if(enumNames.count(baseName)){
						auto evit=enumVariantMap.find(node->member.member);
						if(evit!=enumVariantMap.end())
							return mio_type_new(MioTypeKind::I32);
					}
					for(auto& impNs:importedNamespaces){
						string fullName=impNs+"::"+baseName;
						if(enumNames.count(fullName)){
							auto evit=enumVariantMap.find(node->member.member);
							if(evit!=enumVariantMap.end())
								return mio_type_new(MioTypeKind::I32);
							break;
						}
					}
				}
				error(node->line,node->col,"internal error: cannot resolve member '"+node->member.member+"' type in code generation");
				return nullptr;
			}
			case AstNodeKind::IDENT_EXPR:{
				string name=node->ident.name;
				if(!node->ident.namespace_name.empty())
					name=node->ident.namespace_name+"::"+name;
				auto mit=localMioTypes.find(name);
				if(mit!=localMioTypes.end()&&mit->second){
					return mio_type_clone(mit->second);
				}
				error(node->line,node->col,"internal error: cannot resolve mio type for identifier '"+name+"'");
				return nullptr;
			}
			case AstNodeKind::STRING_LIT:
				return mio_type_new_pointer(mio_type_new(MioTypeKind::CHAR));
			case AstNodeKind::BINARY_EXPR:
				return resolveExprMioType(node->binary.left);
			case AstNodeKind::CALL_EXPR:
				return nullptr;
			case AstNodeKind::ASSIGN_EXPR:
				return resolveExprMioType(node->assign.left);
			case AstNodeKind::CAST_EXPR:
				return node->cast_expr.target_type?mio_type_clone(node->cast_expr.target_type):nullptr;
			case AstNodeKind::SIZEOF_EXPR:
				return mio_type_new(MioTypeKind::USIZE);
			default:
				error(node->line,node->col,"internal error: cannot resolve mio type for expression kind "+std::to_string((int)node->kind));
				return nullptr;
		}
	}
	void genGlobalVar(AstNode* decl){
		if(!decl)return;
		bool isConst=(decl->kind==AstNodeKind::CONST_DECL);
		bool isExtern=isConst?decl->const_decl.is_extern:decl->var_decl.is_extern;
		string name=isConst?decl->const_decl.name:decl->var_decl.name;
		string mangled=mangleName(name);
		if(!currentNamespace.empty())
			namespaceMembers[name]=mangled;
		if(globalVars.count(mangled)){
			error(decl->line,decl->col,"internal error: redefinition of variable '"+mangled+"'");
			return;
		}
		MioType* mt=isConst?decl->const_decl.var_type:decl->var_decl.var_type;
		llvm::Type* ty=convertType(mt,decl);
		llvm::Constant* init=nullptr;
		AstNode* initExpr=isConst?decl->const_decl.init:decl->var_decl.init;
		if(isExtern){
			auto* gv=new llvm::GlobalVariable(*mod,ty,isConst,llvm::GlobalValue::ExternalLinkage,nullptr,mangled);
			globalVars[mangled]=gv;
			return;
		}
		bool needRuntimeInit=false;
		if(initExpr){
			llvm::Value* val=genConstExpr(initExpr);
			if(val&&llvm::isa<llvm::Constant>(val)){
				if(val->getType()!=ty){
					if(auto* ci=llvm::dyn_cast<llvm::ConstantInt>(val)){
						if(ty->isFloatingPointTy())
							val=llvm::ConstantExpr::getCast(llvm::Instruction::SIToFP,ci,ty);
						else
							val=llvm::ConstantExpr::getTruncOrBitCast(ci,ty);
					}else if(auto* cf=llvm::dyn_cast<llvm::ConstantFP>(val)){
						if(ty->isIntegerTy())
							val=llvm::ConstantExpr::getCast(llvm::Instruction::FPToSI,cf,ty);
						else{
							unsigned op=val->getType()->getScalarSizeInBits()>ty->getScalarSizeInBits()
								?llvm::Instruction::FPTrunc:llvm::Instruction::FPExt;
							val=llvm::ConstantExpr::getCast(op,cf,ty);
						}
					}else if(val->getType()->isPointerTy()){
						if(ty->isPointerTy())
							val=llvm::ConstantExpr::getCast(llvm::Instruction::BitCast,llvm::cast<llvm::Constant>(val),ty);
						else if(ty->isIntegerTy())
							val=llvm::ConstantExpr::getCast(llvm::Instruction::PtrToInt,llvm::cast<llvm::Constant>(val),ty);
					}else if(ty->isPointerTy()&&val->getType()->isIntegerTy()){
						val=llvm::ConstantExpr::getCast(llvm::Instruction::IntToPtr,llvm::cast<llvm::Constant>(val),ty);
					}
				}
				init=llvm::cast<llvm::Constant>(val);
			}else{
				needRuntimeInit=true;
			}
		}
		if(!init)init=llvm::Constant::getNullValue(ty);
		bool gvIsConst=isConst&&!needRuntimeInit;
		auto* gv=new llvm::GlobalVariable(*mod,ty,gvIsConst,llvm::GlobalValue::InternalLinkage,init,mangled);
		globalVars[mangled]=gv;
		if(needRuntimeInit){
			genRuntimeGlobalInit(gv,mangled,ty,initExpr);
		}
	}
	void genRuntimeGlobalInit(llvm::GlobalVariable* gv,const string& mangled,llvm::Type* ty,AstNode* initExpr){
		string ctorName="__global_init_"+mangled+"_"+std::to_string(globalCtors.size());
		auto* ctorTy=llvm::FunctionType::get(llvm::Type::getVoidTy(ctx),false);
		auto* ctorFn=llvm::Function::Create(ctorTy,llvm::GlobalValue::InternalLinkage,ctorName,mod.get());
		globalCtors.push_back({65535,ctorFn});
		auto* savedFn=curFn;
		auto* savedBB=curBB;
		auto* entryBlock=llvm::BasicBlock::Create(ctx,"entry",ctorFn);
		curFn=ctorFn;
		curBB=entryBlock;
		b.SetInsertPoint(entryBlock);
		llvm::Value* val=genExpr(initExpr);
		if(val){
			if(val->getType()!=ty){
				val=genCastValue(val,ty,initExpr);
			}
			b.CreateStore(val,gv);
		}
		b.CreateRetVoid();
		curFn=savedFn;
		curBB=savedBB;
		if(curBB)b.SetInsertPoint(curBB);
	}
	void emitGlobalCtors(){
		if(globalCtors.empty())return;
		std::sort(globalCtors.begin(),globalCtors.end(),[](auto& a,auto& b){return a.first<b.first;});
		auto* i32Ty=llvm::Type::getInt32Ty(ctx);
		auto* i8PtrTy=llvm::PointerType::get(ctx,0);
		auto* ctorTy=llvm::StructType::create(ctx,{i32Ty,i8PtrTy,i8PtrTy},"llvm.global_ctors.entry");
		std::vector<llvm::Constant*> ctorEntries;
		for(auto& [priority,fn]:globalCtors){
			auto* entry=llvm::ConstantStruct::get(ctorTy,{
				llvm::ConstantInt::get(i32Ty,priority),
				llvm::ConstantExpr::getBitCast(fn,i8PtrTy),
				llvm::ConstantPointerNull::get(i8PtrTy)
			});
			ctorEntries.push_back(entry);
		}
		auto* arrTy=llvm::ArrayType::get(ctorTy,ctorEntries.size());
		auto* arr=llvm::ConstantArray::get(arrTy,ctorEntries);
		new llvm::GlobalVariable(*mod,arrTy,false,llvm::GlobalValue::AppendingLinkage,arr,"llvm.global_ctors");
	}
	llvm::FunctionType* buildFuncSignature(AstNode* def,bool& isMethod,bool& isCtor,string& name){
		name=def->func_def.name;
		isMethod=!def->func_def.class_name.empty();
		string shortClassName=def->func_def.class_name;
		{
			auto pos=shortClassName.rfind("::");
			if(pos!=string::npos)shortClassName=shortClassName.substr(pos+2);
		}
		isCtor=isMethod&&def->func_def.name==shortClassName;
		llvm::Type* retTy=nullptr;
		if(isCtor){
			retTy=llvm::Type::getVoidTy(ctx);
		}else{
			retTy=convertType(def->func_def.return_type);
			if(def->func_def.return_type&&def->func_def.return_type->kind==MioTypeKind::FUNC)
				retTy=llvm::PointerType::get(ctx,0);
		}
		std::vector<llvm::Type*> paramTys;
		if(isMethod&&!def->func_def.is_static){
			paramTys.push_back(llvm::PointerType::get(ctx,0));
		}
		for(auto& p:def->func_def.params){
			llvm::Type* pt;
			if(p.type&&p.type->kind==MioTypeKind::ARRAY&&p.type->array_size>0)
				pt=llvm::PointerType::get(ctx,0);
			else{
				pt=convertType(p.type);
				if(p.type&&p.type->kind==MioTypeKind::FUNC)
					pt=llvm::PointerType::get(ctx,0);
			}
			paramTys.push_back(pt);
		}
		return llvm::FunctionType::get(retTy,paramTys,def->func_def.is_variadic);
	}
	llvm::Function* declareFunc(AstNode* def){
		if(!def)return nullptr;
		string name;
		bool isMethod,isCtor;
		auto* ft=buildFuncSignature(def,isMethod,isCtor,name);
		string mangledName=name;
		if(isMethod&&!def->func_def.is_static){
			string fullClassName=def->func_def.class_name;
			if(fullClassName.find("::")==string::npos&&!currentNamespace.empty()){
				fullClassName=currentNamespace+"::"+fullClassName;
			}
			mangledName=fullClassName+"::"+name;
			if((isCtor&&def->func_def.params.size()>0)||def->func_def.is_operator||def->func_def.is_literal_operator){
				appendParamMangle(mangledName,def->func_def.params);
			}
		}else if(isMethod&&def->func_def.is_static){
			string fullClassName=def->func_def.class_name;
			if(fullClassName.find("::")==string::npos&&!currentNamespace.empty()){
				fullClassName=currentNamespace+"::"+fullClassName;
			}
			mangledName=fullClassName+"::"+name;
		}else if(!isMethod&&!currentNamespace.empty()){
			mangledName=currentNamespace+"::"+name;
			namespaceMembers[name]=mangledName;
			if(def->func_def.is_literal_operator){
				appendParamMangle(mangledName,def->func_def.params);
			}
		}else if(!isMethod&&currentNamespace.empty()&&!def->func_def.is_extern&&name!="main"){
			mangledName="global::"+name;
			if(def->func_def.is_literal_operator){
				appendParamMangle(mangledName,def->func_def.params);
			}
		}
		llvm::Function* fn=nullptr;
		auto fnIt=funcDecls.find(mangledName);
		if(fnIt!=funcDecls.end()){
			fn=fnIt->second;
		}else{
			fn=llvm::Function::Create(ft,llvm::Function::ExternalLinkage,0,mangledName,mod.get());
			funcDecls[mangledName]=fn;
		}
		funcDefMap[mangledName]=def;
		if(name!=mangledName&&!isCtor&&!def->func_def.is_operator&&!def->func_def.is_literal_operator&&!isMethod){
			if(funcDecls.count(name)&&funcDecls[name]!=fn){
				error(def,"internal error: redefinition of function '"+name+"'");
				return nullptr;
			}
			funcDecls[name]=fn;
		}
		return fn;
	}
	void genFuncDef(AstNode* def){
		if(!def){
			error("null function definition");
			return;
		}
		string dbgName=def->func_def.name;
		auto* savedFn=curFn;
		auto* savedBB=curBB;
		auto* savedThisAlloca=thisAlloca;
		string savedClassName=currentClassName;
		std::vector<std::pair<string,llvm::AllocaInst*>> savedCleanupStack=cleanupStack;
		auto savedLocals=locals;
		auto savedLocalMioTypes=localMioTypes;
		auto savedLabelMap=labelMap;
		labelMap.clear();
		llvm::IRBuilderBase::InsertPoint savedIP;
		bool hadInsertPoint=(b.GetInsertBlock()!=nullptr);
		if(hadInsertPoint){
			savedIP=b.saveIP();
		}
		
		string name=def->func_def.name;
		bool isMethod=!def->func_def.class_name.empty();
		string shortClassName=def->func_def.class_name;
		{
			auto pos=shortClassName.rfind("::");
			if(pos!=string::npos)shortClassName=shortClassName.substr(pos+2);
		}
		bool isCtor=isMethod&&def->func_def.name==shortClassName;
		bool isDtor=isMethod&&!name.empty()&&name[0]=='~';
		llvm::Type* retTy=nullptr;
		if(isCtor){
			retTy=llvm::Type::getVoidTy(ctx);
		}else{
			retTy=convertType(def->func_def.return_type);
			if(def->func_def.return_type&&def->func_def.return_type->kind==MioTypeKind::FUNC)
				retTy=llvm::PointerType::get(ctx,0);
		}
		llvm::Function* fn=declareFunc(def);
		if(!fn)return;
		if(fn->size()>0){
			if(hadInsertPoint)b.restoreIP(savedIP);
			curFn=savedFn;curBB=savedBB;thisAlloca=savedThisAlloca;
			currentClassName=savedClassName;cleanupStack=savedCleanupStack;
			locals=savedLocals;localMioTypes=savedLocalMioTypes;labelMap=savedLabelMap;
			return;
		}
		if(def->func_def.is_extern)return;
		if(def->func_def.is_pure_virtual)return;
		size_t idx=0;
		bool isStatic=def->func_def.is_static;
		if(isMethod&&!isStatic){
			fn->getArg(0)->setName("this");
			idx=1;
		}
		for(auto& arg:fn->args()){
			if(isMethod&&!isStatic&&&arg==fn->getArg(0)){
				continue;
			}
			size_t paramIdx=idx-(isMethod&&!isStatic?1:0);
			if(paramIdx<def->func_def.params.size())
				arg.setName(def->func_def.params[paramIdx].name);
			idx++;
		}
		curFn=fn;
		auto* entry=llvm::BasicBlock::Create(ctx,"entry",fn);
		curBB=entry;
		b.SetInsertPoint(entry);
		locals.clear();
		localMioTypes.clear();
		thisAlloca=nullptr;
		currentClassName.clear();
		if(isMethod&&!isStatic){
			currentClassName=def->func_def.class_name;
			if(currentClassName.find("::")==string::npos&&!currentNamespace.empty()){
				currentClassName=currentNamespace+"::"+currentClassName;
			}
			auto* thisVal=fn->getArg(0);
			auto* alloca=createEntryAlloca(fn,"this",thisVal->getType());
			b.CreateStore(thisVal,alloca);
			thisAlloca=alloca;
			locals["this"]=alloca;
			if(!currentClassName.empty()){
				MioType* structType=mio_type_new_named(MioTypeKind::CLASS,currentClassName);
				localMioTypes["this"]=mio_type_new_pointer(structType);
			}
		}
		for(size_t i=0;i<def->func_def.params.size();i++){
			auto& arg=*(fn->arg_begin()+(isMethod&&!isStatic?1:0)+i);
			auto* alloca=createEntryAlloca(fn,def->func_def.params[i].name,arg.getType());
			b.CreateStore(&arg,alloca);
			locals[def->func_def.params[i].name]=alloca;
			localMioTypes[def->func_def.params[i].name]=def->func_def.params[i].type;
		}
		if(isCtor&&isMethod){
			genConstructorInit(def,fn->getArg(0));
		}
		if(def->func_def.body){
		genBlock(def->func_def.body);
		if(curBB&&!curBB->getTerminator()){
				genCleanupAll();
				if(isDtor){
					auto bit=classBaseMap.find(def->func_def.class_name);
					if(bit!=classBaseMap.end()){
						auto bdit=classDestructorMap.find(bit->second);
						if(bdit!=classDestructorMap.end()){
							llvm::Function* baseDtor=mod->getFunction(bdit->second);
							if(baseDtor&&!baseDtor->arg_empty()){
								auto* thisPtr=fn->getArg(0);
								auto* ptr=b.CreateBitCast(thisPtr,baseDtor->getArg(0)->getType());
								b.CreateCall(baseDtor,{ptr});
							}
						}
					}
				}
				if(retTy->isVoidTy())
					b.CreateRetVoid();
				else
					b.CreateRet(llvm::Constant::getNullValue(retTy));
			}
		}else{
			genCleanupAll();
			if(isDtor){
				auto bit=classBaseMap.find(def->func_def.class_name);
				if(bit!=classBaseMap.end()){
					auto bdit=classDestructorMap.find(bit->second);
					if(bdit!=classDestructorMap.end()){
						llvm::Function* baseDtor=mod->getFunction(bdit->second);
						if(baseDtor&&!baseDtor->arg_empty()){
							auto* thisPtr=fn->getArg(0);
							auto* ptr=b.CreateBitCast(thisPtr,baseDtor->getArg(0)->getType());
							b.CreateCall(baseDtor,{ptr});
						}
					}
				}
			}
			if(retTy->isVoidTy())
				b.CreateRetVoid();
			else
				b.CreateRet(llvm::Constant::getNullValue(retTy));
		}
		curFn=savedFn;
		curBB=savedBB;
		thisAlloca=savedThisAlloca;
		currentClassName=savedClassName;
		cleanupStack=savedCleanupStack;
		locals=savedLocals;
		localMioTypes=savedLocalMioTypes;
		labelMap=savedLabelMap;
		if(hadInsertPoint){
			b.restoreIP(savedIP);
		}
	}
	void genEnumDef(AstNode* def){
		string name=def->enum_def.name;
		string mangled=mangleName(name);
		if(!currentNamespace.empty())
			namespaceMembers[name]=mangled;
		if(enumNames.count(mangled)){
			error(def->line,def->col,"internal error: redefinition of enum '"+mangled+"'");
			return;
		}
		enumNames.insert(mangled);
		int idx=0;
		for(auto& v:def->enum_def.variants){
			enumVariantMap[v.name]=mangled;
			enumVariantValues[v.name]=idx;
			idx++;
		}
	}
	void genUnionDef(AstNode* def){
		string name=def->union_def.name;
		string mangled=mangleName(name);
		if(!currentNamespace.empty())
			namespaceMembers[name]=mangled;
		if(classTypes.count(mangled)){
			auto* existing=classTypes[mangled];
			if(existing->isOpaque()){
				classTypes.erase(mangled);
			}else{
				error(def->line,def->col,"internal error: redefinition of union '"+mangled+"'");
				return;
			}
		}
		llvm::Type* maxTy=llvm::Type::getInt8Ty(ctx);
		size_t maxSize=0;
		for(auto& f:def->union_def.fields){
			llvm::Type* t=convertType(f.type);
			if(t->isFunctionTy())t=llvm::PointerType::get(ctx,0);
			size_t sz=mod->getDataLayout().getTypeAllocSize(t);
			if(sz>maxSize){maxSize=sz;maxTy=t;}
		}
		auto* st=llvm::StructType::create(ctx,{maxTy,llvm::ArrayType::get(llvm::Type::getInt8Ty(ctx),(unsigned)maxSize)},mangled);
		classTypes[mangled]=st;
		unionNames.insert(mangled);
		for(auto& f:def->union_def.fields){
			classFieldIdx[mangled][f.name]=0;
			classFieldTypes[mangled][f.name]=mio_type_clone(f.type);
		}
	}
	void registerClassMethod(AstNode* method,const string& mangled){
		method->func_def.class_name=mangled;
		declareMethod(method);
	}
	void declareClassMethods(AstNode* def){
		if(!def) return;
		for(auto* m:def->class_def.methods){
			if(m->kind==AstNodeKind::FUNC_DEF){
				declareMethod(m);
			}
		}
		for(auto* ctor:def->class_def.constructors){
			if(ctor->kind==AstNodeKind::FUNC_DEF){
				declareMethod(ctor);
			}
		}
		if(def->class_def.destructor){
			declareMethod(def->class_def.destructor);
		}
	}
	void setupClassFields(AstNode* def){
		string name=def->class_def.name;
		string mangled=mangleName(name);
		if(!currentNamespace.empty())
			namespaceMembers[name]=mangled;
		bool isForwardDecl=forwardDeclaredClasses.count(mangled)>0;
		if(classTypes.count(mangled)&&!isForwardDecl){
			error(def->line,def->col,"internal error: redefinition of class '"+mangled+"'");
			return;
		}
		if(isForwardDecl){
			forwardDeclaredClasses.erase(mangled);
		}
		string base_mangled=def->class_def.base_name;
		if(!def->class_def.base_name.empty()&&!currentNamespace.empty()){
			if(classTypes.count(def->class_def.base_name))
				base_mangled=def->class_def.base_name;
			else
				base_mangled=currentNamespace+"::"+def->class_def.base_name;
		}
		if(!def->class_def.base_name.empty()){
			classBaseMap[mangled]=base_mangled;
		}
		classVTableOrder[mangled].clear();
		if(!def->class_def.base_name.empty()){
			auto it=classVTableOrder.find(base_mangled);
			if(it!=classVTableOrder.end()){
				classVTableOrder[mangled]=it->second;
			}
		}
		for(auto* m:def->class_def.methods){
			if(m->kind==AstNodeKind::FUNC_DEF){
				if(m->func_def.is_virtual||m->func_def.is_override||m->func_def.is_pure_virtual){
					bool found=false;
					for(auto& vn:classVTableOrder[mangled]){
						if(vn==m->func_def.name){found=true;break;}
					}
					if(!found)classVTableOrder[mangled].push_back(m->func_def.name);
				}
			}
		}
		std::vector<llvm::Type*> fieldTys;
		bool hasVTable=!classVTableOrder[mangled].empty();
		bool baseHasVTable=false;
		unsigned fieldOffset=0;
		if(hasVTable){
			fieldTys.push_back(llvm::PointerType::get(ctx,0));
			fieldOffset=1;
		}
		unsigned baseFieldCount=0;
		if(!def->class_def.base_name.empty()){
			auto bit=classTypes.find(base_mangled);
			if(bit!=classTypes.end()){
				auto* baseST=bit->second;
				baseHasVTable=!classVTableOrder[base_mangled].empty();
				unsigned startIdx=baseHasVTable?1:0;
				for(unsigned i=startIdx;i<baseST->getNumElements();i++){
					fieldTys.push_back(baseST->getElementType(i));
					baseFieldCount++;
				}
			}
		}
		for(auto& f:def->class_def.fields){
			llvm::Type* ft=convertType(f.type);
			fieldTys.push_back(ft);
		}
		llvm::StructType* st;
		if(isForwardDecl){
			st=classTypes[mangled];
			st->setBody(fieldTys);
		}else{
			st=llvm::StructType::create(ctx,fieldTys,mangled);
			classTypes[mangled]=st;
		}
		unsigned fidx=fieldOffset+baseFieldCount;
		for(unsigned i=0;i<def->class_def.fields.size();i++){
			classFieldIdx[mangled][def->class_def.fields[i].name]=fidx;
			classFieldTypes[mangled][def->class_def.fields[i].name]=mio_type_clone(def->class_def.fields[i].type);
			fidx++;
		}
		if(!def->class_def.base_name.empty()){
			auto it=classFieldIdx.find(base_mangled);
			if(it!=classFieldIdx.end()){
				unsigned baseVOff=baseHasVTable?1:0;
				unsigned derivedVOff=hasVTable?1:0;
				for(auto& [fname,idx]:it->second){
					classFieldIdx[mangled][fname]=idx-baseVOff+derivedVOff;
				}
			}
			auto bft=classFieldTypes.find(base_mangled);
			if(bft!=classFieldTypes.end()){
				for(auto& [fn,ft]:bft->second)
					classFieldTypes[mangled][fn]=mio_type_clone(ft);
			}
		}
	}
	void genClassMethods(AstNode* def){
		string name=def->class_def.name;
		string mangled=mangleName(name);
		for(auto* m:def->class_def.methods){
			if(m->kind==AstNodeKind::FUNC_DEF){
				registerClassMethod(m,mangled);
			}
		}
		if(!def->class_def.constructors.empty()){
			for(auto* ctor:def->class_def.constructors){
				registerClassMethod(ctor,mangled);
			}
		}
		if(def->class_def.destructor){
			registerClassMethod(def->class_def.destructor,mangled);
		}
		for(auto* m:def->class_def.methods){
			if(m->kind==AstNodeKind::FUNC_DEF){
				genFuncBody(m);
			}
		}
		bool hasVTable=!classVTableOrder[mangled].empty();
		if(hasVTable) genVTable(mangled);
		if(!def->class_def.constructors.empty()){
			for(auto* ctor:def->class_def.constructors){
				genFuncBody(ctor);
			}
		}
		if(def->class_def.destructor){
			genFuncBody(def->class_def.destructor);
			classDestructorMap[mangled]=mangled+"::~"+name;
		}
	}
	void genClassDef(AstNode* def){
		string savedFilename=filename;
		if(def->filename) filename=*def->filename;
		setupClassFields(def);
		genClassMethods(def);
		for(auto* nc:def->class_def.nested_classes){
			genClassDef(nc);
		}
		filename=savedFilename;
	}
	void declareMethod(AstNode* def){
		if(!def) return;
		string name;
		bool isMethod,isCtor;
		auto* ft=buildFuncSignature(def,isMethod,isCtor,name);
		string mangledName=name;
		if(isMethod&&!def->func_def.is_static){
			string fullClassName=def->func_def.class_name;
			if(fullClassName.find("::")==string::npos&&!currentNamespace.empty()){
				fullClassName=currentNamespace+"::"+fullClassName;
			}
			mangledName=fullClassName+"::"+name;
			if(isCtor&&def->func_def.params.size()>0){
				appendParamMangle(mangledName,def->func_def.params);
			}
			if(def->func_def.is_operator){
				appendParamMangle(mangledName,def->func_def.params);
			}
		}else if(isMethod&&def->func_def.is_static){
			string fullClassName=def->func_def.class_name;
			if(fullClassName.find("::")==string::npos&&!currentNamespace.empty()){
				fullClassName=currentNamespace+"::"+fullClassName;
			}
			mangledName=fullClassName+"::"+name;
		}else if(!isMethod&&!currentNamespace.empty()){
			mangledName=currentNamespace+"::"+name;
		}
		if(funcDecls.count(mangledName))return;
		auto* fn=llvm::Function::Create(ft,llvm::Function::ExternalLinkage,0,mangledName,mod.get());
		funcDecls[mangledName]=fn;
		funcDefMap[mangledName]=def;
	}
	void genFuncBody(AstNode* def){
		if(!def) return;
		string mangledName=def->func_def.name;
		bool isMethod=!def->func_def.class_name.empty();
		string shortClassName=def->func_def.class_name;
		{
			auto pos=shortClassName.rfind("::");
			if(pos!=string::npos)shortClassName=shortClassName.substr(pos+2);
		}
		bool isCtor=isMethod&&def->func_def.name==shortClassName;
		if(isMethod&&!def->func_def.is_static){
			string fullClassName=def->func_def.class_name;
			if(fullClassName.find("::")==string::npos&&!currentNamespace.empty()){
				fullClassName=currentNamespace+"::"+fullClassName;
			}
			mangledName=fullClassName+"::"+def->func_def.name;
			if(isCtor&&def->func_def.params.size()>0){
				appendParamMangle(mangledName,def->func_def.params);
			}
			if(def->func_def.is_operator){
				appendParamMangle(mangledName,def->func_def.params);
			}
		}else if(isMethod&&def->func_def.is_static){
			string fullClassName=def->func_def.class_name;
			if(fullClassName.find("::")==string::npos&&!currentNamespace.empty()){
				fullClassName=currentNamespace+"::"+fullClassName;
			}
			mangledName=fullClassName+"::"+def->func_def.name;
		}else if(!isMethod&&!currentNamespace.empty()){
			mangledName=currentNamespace+"::"+def->func_def.name;
		}else if(!isMethod&&currentNamespace.empty()&&!def->func_def.is_extern&&def->func_def.name!="main"){
			mangledName="global::"+def->func_def.name;
		}
		auto fnIt=funcDecls.find(mangledName);
		if(fnIt==funcDecls.end())return;
		llvm::Function* fn=fnIt->second;
		if(fn->size()>0)return;
		genFuncDef(def);
	}
	void genVTable(const string& className){
		auto& vorder=classVTableOrder[className];
		if(vorder.empty())return;
		std::vector<llvm::Type*> vtableFieldTys;
		std::vector<llvm::Constant*> vtableEntries;
		std::vector<llvm::FunctionType*> vtableFuncTypes;
		for(auto& vname:vorder){
			string mangledName=className+"::"+vname;
			llvm::Function* fn=mod->getFunction(mangledName);
			if(!fn){
				fn=mod->getFunction(vname);
			}
			if(!fn){
				string searchClass=className;
				while(!fn){
					auto baseIt=classBaseMap.find(searchClass);
					if(baseIt==classBaseMap.end()||baseIt->second.empty())break;
					searchClass=baseIt->second;
					string baseMangled=searchClass+"::"+vname;
					fn=mod->getFunction(baseMangled);
					if(!fn)fn=mod->getFunction(vname);
				}
			}
			if(!fn){
				error("internal error: virtual method '"+className+"::"+vname+"' not found for vtable");
				vtableFieldTys.push_back(llvm::PointerType::get(ctx,0));
				vtableEntries.push_back(llvm::ConstantPointerNull::get(llvm::PointerType::get(ctx,0)));
				vtableFuncTypes.push_back(nullptr);
				continue;
			}
			vtableFieldTys.push_back(llvm::PointerType::get(ctx,0));
			vtableEntries.push_back(fn);
			vtableFuncTypes.push_back(fn->getFunctionType());
		}
		auto* vtableTy=llvm::StructType::create(ctx,vtableFieldTys,className+"_vtable");
		classVTableTypes[className]=vtableTy;
		classVTableFuncTypes[className]=vtableFuncTypes;
		auto* vtableConst=llvm::ConstantStruct::get(vtableTy,vtableEntries);
		auto* gv=new llvm::GlobalVariable(*mod,vtableTy,true,llvm::GlobalValue::InternalLinkage,vtableConst,className+"_vtable_inst");
		classVTableGlobals[className]=gv;
	}
	void genConstructorInit(AstNode* def,llvm::Value* thisPtr){
		string className=def->func_def.class_name;
		auto* st=classTypes[className];
		if(!st){
			error("internal error: class type '"+className+"' not found for constructor initialization");
			return;
		}
		if(thisPtr->getType()!=llvm::PointerType::get(ctx,0)){
			thisPtr=b.CreateBitCast(thisPtr,llvm::PointerType::get(ctx,0));
		}
		auto it=classBaseMap.find(className);
		if(it!=classBaseMap.end()&&!it->second.empty()){
			string baseCtorName=it->second+"::"+it->second;
			llvm::Function* baseCtor=mod->getFunction(baseCtorName);
			if(baseCtor){
				std::vector<llvm::Value*> baseCtorArgs;
				baseCtorArgs.push_back(thisPtr);
				for(size_t i=1;i<curFn->arg_size();i++){
					baseCtorArgs.push_back(curFn->getArg(i));
				}
				b.CreateCall(baseCtor,baseCtorArgs);
			}
		}
		if(classVTableGlobals.count(className)){
			auto* vtableGV=classVTableGlobals[className];
			auto* st=classTypes[className];
			if(!st){
				error("internal error: class type '"+className+"' not found for vtable initialization");
				return;
			}
			auto* vtablePtr=b.CreateGEP(st,thisPtr,{
				llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),0),
				llvm::ConstantInt::get(llvm::Type::getInt32Ty(ctx),0)
			});
			b.CreateStore(vtableGV,vtablePtr);
		}
		for(auto& init:def->func_def.init_list){
			llvm::Value* val=genExpr(init.expr);
			if(!val){
				error("failed to generate initializer for field '"+init.name+"'");
				return;
			}
			auto fit=classFieldIdx.find(className);
			if(fit!=classFieldIdx.end()){
				auto fi=fit->second.find(init.name);
				if(fi!=fit->second.end()){
					auto sit=classTypes.find(className);
					if(sit!=classTypes.end()){
						auto* st=sit->second;
						unsigned idx=fi->second;
						llvm::Value* gep=b.CreateGEP(st,thisPtr,{
							llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),0),
							llvm::ConstantInt::get(llvm::Type::getInt32Ty(ctx),idx)
						});
						llvm::Type* fieldTy=st->getElementType(idx);
						if(val->getType()!=fieldTy)val=genCastValue(val,fieldTy,init.expr);
						b.CreateStore(val,gep);
					}
				}
			}
		}
	}
	void genBlock(AstNode* block){
		size_t savedSize=cleanupStack.size();
		if(block->kind==AstNodeKind::BLOCK){
			for(auto* stmt:block->block.stmts)genStmt(stmt);
			if(block->block.is_scope){
				if(curBB&&!curBB->getTerminator())
					emitScopeCleanup(savedSize);
				cleanupStack.resize(savedSize);
			}
		}else{
			genStmt(block);
		}
	}
	llvm::Function* findDestructor(const string& typeName){
		auto dit=classDestructorMap.find(typeName);
		if(dit!=classDestructorMap.end())
			return mod->getFunction(dit->second);
		for(auto& impNs:importedNamespaces){
			string fullName=impNs+"::"+typeName;
			auto dit2=classDestructorMap.find(fullName);
			if(dit2!=classDestructorMap.end())
				return mod->getFunction(dit2->second);
		}
		return nullptr;
	}
	void emitScopeCleanup(size_t savedSize){
		for(int i=(int)cleanupStack.size()-1;i>=(int)savedSize;i--){
			auto& entry=cleanupStack[i];
			llvm::Function* dtor=findDestructor(entry.first);
			if(!dtor||dtor->arg_empty())continue;
			auto* ptr=b.CreateBitCast(entry.second,dtor->getArg(0)->getType());
			b.CreateCall(dtor,{ptr});
		}
	}
	void genScopeExit(size_t savedSize){
		emitScopeCleanup(savedSize);
		cleanupStack.resize(savedSize);
	}
	void genCleanupAll(){emitScopeCleanup(0);}
	void genStmt(AstNode* stmt){
		if(!curBB)return;
		if(stmt&&stmt->kind==AstNodeKind::LABEL_STMT){
			genLabelStmt(stmt);
			return;
		}
		if(curBB->getTerminator())return;
		switch(stmt->kind){
			case AstNodeKind::VAR_DECL:		genVarDecl(stmt);break;
			case AstNodeKind::CONST_DECL:	genVarDecl(stmt);break;
			case AstNodeKind::IF_STMT:		genIfStmt(stmt);break;
			case AstNodeKind::WHILE_STMT:	genWhileStmt(stmt);break;
			case AstNodeKind::FOR_STMT:		genForStmt(stmt);break;
			case AstNodeKind::RETURN_STMT:	genReturnStmt(stmt);break;
			case AstNodeKind::EXPR_STMT:	genExprStmt(stmt);break;
			case AstNodeKind::ASSIGN_EXPR:	genAssign(stmt);break;
			case AstNodeKind::BLOCK:		genBlock(stmt);break;
			case AstNodeKind::BREAK_STMT:	genBreakStmt();break;
			case AstNodeKind::CONTINUE_STMT:genContinueStmt();break;
			case AstNodeKind::GOTO_STMT:	genGotoStmt(stmt);break;
			case AstNodeKind::LABEL_STMT:	genLabelStmt(stmt);break;
			default:{
				llvm::Value* v=genExpr(stmt);
				if(!v)error(stmt->line,stmt->col,"failed to generate expression statement");
				break;
			}
		}
	}
	void genVarDecl(AstNode* decl){
		bool isConst=(decl->kind==AstNodeKind::CONST_DECL);
		string name=isConst?decl->const_decl.name:decl->var_decl.name;
		MioType* mt=isConst?decl->const_decl.var_type:decl->var_decl.var_type;
		AstNode* initExpr=isConst?decl->const_decl.init:decl->var_decl.init;
		bool isRef=mt&&(mt->kind==MioTypeKind::REFERENCE||mt->kind==MioTypeKind::RVALUE_REFERENCE);
		llvm::Type* ty=convertType(mt,decl);
		if(isRef){
			ty=llvm::PointerType::get(ctx,0);
		}
		if(mt&&mt->kind==MioTypeKind::FUNC){
			ty=llvm::PointerType::get(ctx,0);
		}
		auto* alloca=createEntryAlloca(curFn,name,ty);
		locals[name]=alloca;
		localMioTypes[name]=mt;
		if(initExpr){
			llvm::Value* val=nullptr;
			if(isRef){
				if(mt->kind==MioTypeKind::RVALUE_REFERENCE){
					val=genExpr(initExpr);
					if(!val){
						error(decl->line,decl->col,"failed to generate initializer for '"+name+"'");
						return;
					}
					if(val->getType()->isVoidTy()){
						error(decl->line,decl->col,"cannot bind rvalue reference to void expression");
						return;
					}
					llvm::Value* tmpAlloca=createEntryAlloca(curFn,name+".tmp",val->getType());
					b.CreateStore(val,tmpAlloca);
					val=tmpAlloca;
				}else{
					val=genLValue(initExpr);
					if(!val){
						error(decl->line,decl->col,"failed to generate reference initializer for '"+name+"'");
						return;
					}
					if(val->getType()!=ty)val=b.CreateBitCast(val,ty);
				}
				b.CreateStore(val,alloca);
			}else if(mt&&mt->kind==MioTypeKind::CLASS&&(initExpr->kind==AstNodeKind::IDENT_EXPR||initExpr->kind==AstNodeKind::MEMBER_EXPR)){
				MioType* initMT=resolveExprMioType(initExpr);
				if(initMT&&initMT->kind==MioTypeKind::CLASS&&initMT->name==mt->name){
					string className=mt->name;
					auto pos=className.rfind("::");
					string shortName=(pos!=string::npos)?className.substr(pos+2):className;
					string copyCtorName=className+"::"+shortName+"("+className+")";
					llvm::Function* copyCtor=mod->getFunction(copyCtorName);
					if(copyCtor){
						llvm::Value* srcVal=genExpr(initExpr);
						if(!srcVal){
							error(decl->line,decl->col,"failed to generate initializer for '"+name+"'");
							return;
						}
						auto* paramTy=copyCtor->getFunctionType()->getParamType(1);
						if(srcVal->getType()!=paramTy)
							srcVal=genCastValue(srcVal,paramTy,initExpr);
						b.CreateCall(copyCtor,{alloca,srcVal});
					}else{
						val=genExpr(initExpr);
						if(!val){
							error(decl->line,decl->col,"failed to generate initializer for '"+name+"'");
							return;
						}
						if(val->getType()!=ty)val=genCastValue(val,ty,initExpr);
						b.CreateStore(val,alloca);
					}
				}else{
					val=genExpr(initExpr);
					if(!val){
						error(decl->line,decl->col,"failed to generate initializer for '"+name+"'");
						return;
					}
					if(val->getType()!=ty)val=genCastValue(val,ty,initExpr);
					b.CreateStore(val,alloca);
				}
			}else{
				val=genExpr(initExpr);
				if(!val){
					error(decl->line,decl->col,"failed to generate initializer for '"+name+"'");
					return;
				}
				if(val->getType()!=ty)val=genCastValue(val,ty,initExpr);
				b.CreateStore(val,alloca);
			}
		}
		if(mt&&mt->kind==MioTypeKind::CLASS){
			auto dit=classDestructorMap.find(mt->name);
			if(dit==classDestructorMap.end()){
				for(auto& impNs:importedNamespaces){
					string fullName=impNs+"::"+mt->name;
					dit=classDestructorMap.find(fullName);
					if(dit!=classDestructorMap.end())break;
				}
			}
			if(dit!=classDestructorMap.end()){
				cleanupStack.push_back({mt->name,alloca});
			}
		}
	}
	void genIfStmt(AstNode* stmt){
		llvm::Function* fn=curBB->getParent();
		llvm::BasicBlock* thenBB=llvm::BasicBlock::Create(ctx,"then",fn);
		llvm::BasicBlock* elseBB=nullptr;
		llvm::BasicBlock* mergeBB=llvm::BasicBlock::Create(ctx,"ifcont",fn);
		AstNode* elseBody=stmt->if_stmt.else_body;
		if(elseBody)elseBB=llvm::BasicBlock::Create(ctx,"else",fn);
		b.CreateCondBr(genCond(stmt->if_stmt.cond),thenBB,elseBB?elseBB:mergeBB);
		b.SetInsertPoint(thenBB);
		curBB=thenBB;
		genBlock(stmt->if_stmt.then_body);
		if(!curBB->getTerminator())b.CreateBr(mergeBB);
		if(elseBody){
			b.SetInsertPoint(elseBB);
			curBB=elseBB;
			genBlock(elseBody);
			if(!curBB->getTerminator())b.CreateBr(mergeBB);
		}
		b.SetInsertPoint(mergeBB);
		curBB=mergeBB;
	}
	void genWhileStmt(AstNode* stmt){
		llvm::Function* fn=curBB->getParent();
		size_t cleanupDepth=cleanupStack.size();
		llvm::BasicBlock* condBB=llvm::BasicBlock::Create(ctx,"while.cond",fn);
		llvm::BasicBlock* bodyBB=llvm::BasicBlock::Create(ctx,"while.body",fn);
		llvm::BasicBlock* endBB=llvm::BasicBlock::Create(ctx,"while.end",fn);
		breakStack.push_back(endBB);
		continueStack.push_back(condBB);
		breakCleanupStack.push_back(cleanupDepth);
		continueCleanupStack.push_back(cleanupDepth);
		b.CreateBr(condBB);
		b.SetInsertPoint(condBB);
		curBB=condBB;
		b.CreateCondBr(genCond(stmt->while_stmt.cond),bodyBB,endBB);
		b.SetInsertPoint(bodyBB);
		curBB=bodyBB;
		genBlock(stmt->while_stmt.body);
		if(!curBB->getTerminator())b.CreateBr(condBB);
		b.SetInsertPoint(endBB);
		curBB=endBB;
		breakStack.pop_back();
		continueStack.pop_back();
		breakCleanupStack.pop_back();
		continueCleanupStack.pop_back();
	}
	void genForStmt(AstNode* stmt){
		llvm::Function* fn=curBB->getParent();
		auto savedLocals=locals;
		auto savedMioTypes=localMioTypes;
		size_t breakCleanupDepth=cleanupStack.size();
		if(stmt->for_stmt.init)genStmt(stmt->for_stmt.init);
		size_t continueCleanupDepth=cleanupStack.size();
		llvm::BasicBlock* condBB=llvm::BasicBlock::Create(ctx,"for.cond",fn);
		llvm::BasicBlock* bodyBB=llvm::BasicBlock::Create(ctx,"for.body",fn);
		llvm::BasicBlock* updateBB=llvm::BasicBlock::Create(ctx,"for.update",fn);
		llvm::BasicBlock* normalExitBB=llvm::BasicBlock::Create(ctx,"for.cleanup",fn);
		llvm::BasicBlock* endBB=llvm::BasicBlock::Create(ctx,"for.end",fn);
		breakStack.push_back(endBB);
		continueStack.push_back(updateBB);
		breakCleanupStack.push_back(breakCleanupDepth);
		continueCleanupStack.push_back(continueCleanupDepth);
		b.CreateBr(condBB);
		b.SetInsertPoint(condBB);
		curBB=condBB;
		if(stmt->for_stmt.cond)b.CreateCondBr(genCond(stmt->for_stmt.cond),bodyBB,normalExitBB);
		else b.CreateBr(bodyBB);
		b.SetInsertPoint(bodyBB);
		curBB=bodyBB;
		genBlock(stmt->for_stmt.body);
		if(!curBB->getTerminator())b.CreateBr(updateBB);
		b.SetInsertPoint(updateBB);
		curBB=updateBB;
		if(stmt->for_stmt.update)genExpr(stmt->for_stmt.update);
		b.CreateBr(condBB);
		b.SetInsertPoint(normalExitBB);
		curBB=normalExitBB;
		genScopeExit(breakCleanupDepth);
		b.CreateBr(endBB);
		b.SetInsertPoint(endBB);
		curBB=endBB;
		breakStack.pop_back();
		continueStack.pop_back();
		breakCleanupStack.pop_back();
		continueCleanupStack.pop_back();
		cleanupStack.resize(breakCleanupDepth);
		locals=savedLocals;
		localMioTypes=savedMioTypes;
	}
	void genBreakStmt(){
		if(!breakStack.empty()){
			emitScopeCleanup(breakCleanupStack.back());
			b.CreateBr(breakStack.back());
		}
	}
	void genContinueStmt(){
		if(!continueStack.empty()){
			emitScopeCleanup(continueCleanupStack.back());
			b.CreateBr(continueStack.back());
		}
	}
	void genGotoStmt(AstNode* stmt){
		string label=stmt->goto_stmt.label;
		auto it=labelMap.find(label);
		llvm::BasicBlock* target=nullptr;
		if(it!=labelMap.end()){
			target=it->second;
		}else{
			target=llvm::BasicBlock::Create(ctx,label,curFn);
			labelMap[label]=target;
		}
		b.CreateBr(target);
	}
	void genLabelStmt(AstNode* stmt){
		string label=stmt->label_stmt.label;
		auto it=labelMap.find(label);
		llvm::BasicBlock* target=nullptr;
		if(it!=labelMap.end()){
			target=it->second;
		}else{
			target=llvm::BasicBlock::Create(ctx,label,curFn);
			labelMap[label]=target;
		}
		if(curBB&&!curBB->getTerminator()){
			b.CreateBr(target);
		}
		curBB=target;
		b.SetInsertPoint(target);
	}
	void genReturnStmt(AstNode* stmt){
		if(stmt->return_stmt.value){
			llvm::Value* val=genExpr(stmt->return_stmt.value);
			if(!val){
				error(stmt->line,stmt->col,"failed to generate return value");
				return;
			}
			llvm::Type* retTy=curFn->getReturnType();
			if(val->getType()!=retTy){
				if(val->getType()->isPointerTy()&&retTy->isStructTy()){
					val=b.CreateLoad(retTy,val);
				}else{
					val=genCastValue(val,retTy,stmt->return_stmt.value);
				}
			}
			genCleanupAll();
			b.CreateRet(val);
		}else{
			genCleanupAll();
			b.CreateRetVoid();
		}
	}
	void genExprStmt(AstNode* stmt){
		llvm::Value* v=genExpr(stmt->expr_stmt.expr);
		if(!v&&stmt->expr_stmt.expr->kind!=AstNodeKind::CALL_EXPR){
			error(stmt->line,stmt->col,"failed to generate expression");
		}
	}
	void genAssign(AstNode* expr){
		llvm::Value* rhs=genExpr(expr->assign.right);
		if(!rhs){
			error(expr->line,expr->col,"failed to generate right-hand side of assignment");
			return;
		}
		AstNode* lhs=expr->assign.left;
		llvm::Value* ptr=genLValue(lhs);
		if(!ptr){
			error(expr->line,expr->col,"failed to generate left-hand side of assignment");
			return;
		}
		llvm::Type* valTy=ptr->getType();
		if(valTy->isPointerTy()){
			llvm::Type* elemTy=resolveExprType(lhs);
			if(rhs->getType()!=elemTy)rhs=genCastValue(rhs,elemTy,expr->assign.right);
		}
		b.CreateStore(rhs,ptr);
	}
	llvm::Value* genLValue(AstNode* node){
		if(!node)return nullptr;
		switch(node->kind){
			case AstNodeKind::IDENT_EXPR:{
				string name=node->ident.name;
				if(node->ident.namespace_name=="::"){
					auto git=globalVars.find(name);
					if(git!=globalVars.end())return git->second;
					error(node->line,node->col,"internal error: undefined global variable '"+name+"'");
					return nullptr;
				}
				if(!node->ident.namespace_name.empty())
					name=node->ident.namespace_name+"::"+name;
				auto it=locals.find(name);
				if(it!=locals.end()){
					auto mit=localMioTypes.find(name);
					if(mit!=localMioTypes.end()&&(mit->second->kind==MioTypeKind::REFERENCE||mit->second->kind==MioTypeKind::RVALUE_REFERENCE)){
						return b.CreateLoad(it->second->getAllocatedType(),it->second);
					}
					if(name=="this"&&currentClassName.empty()){
						auto git2=globalVars.find("this");
						if(git2!=globalVars.end())return git2->second;
					}
					return it->second;
				}
				auto git=globalVars.find(name);
				if(git!=globalVars.end())return git->second;
				for(auto& impNs:importedNamespaces){
					string fullName=impNs+"::"+name;
					auto git2=globalVars.find(fullName);
					if(git2!=globalVars.end())return git2->second;
				}
				return nullptr;
			}
			case AstNodeKind::INDEX_EXPR:{
				if(!node->index_expr.resolved_op_method.empty()){
					llvm::Function* callee=funcDecls[node->index_expr.resolved_op_method];
					if(!callee){
						error(node->line,node->col,"internal error: operator[] for class not found");
						return nullptr;
					}
					std::vector<llvm::Value*> args;
					llvm::Value* thisPtr=genLValue(node->index_expr.base);
					if(!thisPtr)thisPtr=genExpr(node->index_expr.base);
					if(thisPtr){
						auto* calleeThisTy=callee->getFunctionType()->getParamType(0);
						if(auto* ai=llvm::dyn_cast<llvm::AllocaInst>(thisPtr)){
							if(ai->getAllocatedType()->isPointerTy())
								thisPtr=b.CreateLoad(ai->getAllocatedType(),thisPtr);
						}
						if(thisPtr->getType()!=calleeThisTy){
							thisPtr=b.CreateBitCast(thisPtr,calleeThisTy);
						}
					}
					args.push_back(thisPtr);
					llvm::Value* idx=genExpr(node->index_expr.index);
					if(idx)args.push_back(idx);
					return b.CreateCall(callee,args);
				}
				MioType* baseMio=resolveExprMioType(node->index_expr.base);
				if(!baseMio){
					error(node->line,node->col,"internal error: cannot use operator[] on expression with unknown type");
					return nullptr;
				}
				if(baseMio->kind!=MioTypeKind::POINTER&&baseMio->kind!=MioTypeKind::ARRAY){
				error(node->line,node->col,"internal error: operator[] requires a pointer or class with operator[],but got '"+mio_type_str(baseMio)+"'");
				return nullptr;
			}
			llvm::Value* base=genExpr(node->index_expr.base);
			if(!base)return nullptr;
			llvm::Value* idx=genExpr(node->index_expr.index);
			if(!idx)return nullptr;
			llvm::Type* elemTy=resolveExprType(node);
			if(!idx->getType()->isIntegerTy(64)){
				if(idx->getType()->isIntegerTy()){
					auto* intTy=llvm::cast<llvm::IntegerType>(idx->getType());
					if(intTy->getBitWidth()<=32){
						idx=b.CreateZExt(idx,llvm::Type::getInt64Ty(ctx));
					}else{
						idx=b.CreateSExt(idx,llvm::Type::getInt64Ty(ctx));
					}
				}else{
					error(node->line,node->col,"internal error: index must be an integer type");
					return nullptr;
				}
			}
			if(baseMio->kind==MioTypeKind::ARRAY){
				if(auto* ai=llvm::dyn_cast<llvm::AllocaInst>(base)){
					llvm::Value* zero=llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),0);
					return b.CreateGEP(ai->getAllocatedType(),base,{zero,idx});
				}
			}
			return b.CreateGEP(elemTy,base,idx);
			}
			case AstNodeKind::MEMBER_EXPR:{
				llvm::Value* base=genLValue(node->member.base);
				if(!base)base=genExpr(node->member.base);
				if(!base)return nullptr;
				string className;
				if(node->member.base->type){
					if(node->member.base->type->kind==MioTypeKind::POINTER&&node->member.base->type->base_type){
						MioType* inner=node->member.base->type->base_type;
						if(!inner->name.empty())
							className=inner->name;
						else if(inner->kind==MioTypeKind::POINTER&&inner->base_type&&!inner->base_type->name.empty())
							className=inner->base_type->name;
					}else if(!node->member.base->type->name.empty())
						className=node->member.base->type->name;
				}
				if(className.empty()&&node->member.base->kind==AstNodeKind::IDENT_EXPR){
					if(node->member.base->ident.name=="this"&&!currentClassName.empty()){
						className=currentClassName;
					}else{
						auto mit=localMioTypes.find(node->member.base->ident.name);
						if(mit!=localMioTypes.end()&&mit->second){
							if(mit->second->kind==MioTypeKind::CLASS||mit->second->kind==MioTypeKind::UNION)
								className=mit->second->name;
							else if(mit->second->kind==MioTypeKind::POINTER&&mit->second->base_type&&(mit->second->base_type->kind==MioTypeKind::CLASS||mit->second->base_type->kind==MioTypeKind::UNION))
								className=mit->second->base_type->name;
						}
					}
				}
				if(className.empty())return nullptr;
				string resolvedClassName=resolveClassName(className);
				if(!classFieldIdx.count(resolvedClassName))return nullptr;
				auto mit=classFieldIdx[resolvedClassName].find(node->member.member);
				if(mit==classFieldIdx[resolvedClassName].end()){
					error(node->line,node->col,"internal error: field '"+node->member.member+"' not found in class '"+className+"'");
					return nullptr;
				}
				unsigned idx=mit->second;
				auto sit=classTypes.find(resolvedClassName);
				llvm::StructType* st=sit!=classTypes.end()?sit->second:nullptr;
				if(!st)return nullptr;
				llvm::Value* ptr=base;
				if(auto* ai=llvm::dyn_cast<llvm::AllocaInst>(ptr)){
					if(ai->getAllocatedType()->isPointerTy())
						ptr=b.CreateLoad(ai->getAllocatedType(),ptr);
					else if(ai->getAllocatedType()->isStructTy()){
						ptr=ai;
					}else{
						error(node,"internal error: cannot access member '"+node->member.member+"' on non-class type");
						return nullptr;
					}
				}
				bool lvalueLoadedFromAlloca=false;
				if(auto* lai=llvm::dyn_cast<llvm::AllocaInst>(base)){
					if(lai->getAllocatedType()->isPointerTy())lvalueLoadedFromAlloca=true;
				}
				bool lvalueBaseIsPointer=false;
				if(node->member.base->type&&node->member.base->type->kind==MioTypeKind::POINTER){
					bool lvAlreadyDeref=lvalueLoadedFromAlloca;
					if(node->member.base->kind==AstNodeKind::UNARY_EXPR
						&&node->member.base->unary.op==TOK_BIT_AND)lvAlreadyDeref=true;
					lvalueBaseIsPointer=!lvAlreadyDeref;
				}else if(node->member.base->kind==AstNodeKind::MEMBER_EXPR){
					string lvalueBaseClassName;
					if(node->member.base->member.base->kind==AstNodeKind::IDENT_EXPR&&node->member.base->member.base->ident.name=="this"){
						lvalueBaseClassName=currentClassName;
					}else if(node->member.base->member.base->type){
						if(node->member.base->member.base->type->kind==MioTypeKind::POINTER&&node->member.base->member.base->type->base_type)
							lvalueBaseClassName=node->member.base->member.base->type->base_type->name;
						else
							lvalueBaseClassName=node->member.base->member.base->type->name;
					}
					if(!lvalueBaseClassName.empty()){
						string lvalueBaseResolved=resolveClassName(lvalueBaseClassName);
						auto ftit=classFieldTypes.find(lvalueBaseResolved);
						if(ftit!=classFieldTypes.end()){
							auto fti=ftit->second.find(node->member.base->member.member);
							if(fti!=ftit->second.end()&&fti->second){
								lvalueBaseIsPointer=(fti->second->kind==MioTypeKind::POINTER);
							}
						}
					}
				}
				if(lvalueBaseIsPointer){
					if(ptr->getType()->isPointerTy()&&!ptr->getType()->isStructTy()){
						ptr=b.CreateLoad(llvm::PointerType::get(ctx,0),ptr);
					}
				}
				if(!ptr->getType()->isPointerTy()){
					if(ptr->getType()->isStructTy()){
						auto* tmpAlloca=createEntryAlloca(curFn,"tmpstruct",st);
						b.CreateStore(ptr,tmpAlloca);
						ptr=tmpAlloca;
					}else{
						error(node,"internal error: cannot access member '"+node->member.member+"' on value");
						return nullptr;
					}
				}
				ptr=b.CreateBitCast(ptr,llvm::PointerType::get(ctx,0));
				llvm::Value* idx0=llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),0);
				llvm::Value* idx1=llvm::ConstantInt::get(llvm::Type::getInt32Ty(ctx),idx);
				llvm::Value* gep=b.CreateGEP(st,ptr,{idx0,idx1});
				if(unionNames.count(className)){
					auto ftit=classFieldTypes.find(className);
					if(ftit!=classFieldTypes.end()){
						auto fti=ftit->second.find(node->member.member);
						if(fti!=ftit->second.end()){
							gep=b.CreateBitCast(gep,llvm::PointerType::get(ctx,0));
						}
					}
				}
				return gep;
			}
			case AstNodeKind::UNARY_EXPR:
				if(node->unary.op==TOK_STAR){
					llvm::Value* op=genExpr(node->unary.operand);
					if(op&&op->getType()->isPointerTy())return op;
				}
				return nullptr;
			default:return nullptr;
		}
	}
	llvm::Value* genExpr(AstNode* node){
		if(!node)return nullptr;
		switch(node->kind){
			case AstNodeKind::INT_LIT:
				return llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),node->int_lit.value);
			case AstNodeKind::FLOAT_LIT:
				return llvm::ConstantFP::get(llvm::Type::getDoubleTy(ctx),node->float_lit.value);
			case AstNodeKind::BOOL_LIT:
				return llvm::ConstantInt::get(llvm::Type::getInt1Ty(ctx),node->bool_lit.value?1:0);
			case AstNodeKind::CHAR_LIT:
				return llvm::ConstantInt::get(llvm::Type::getInt8Ty(ctx),node->char_lit.value);
			case AstNodeKind::STRING_LIT:
				return genStringRef(genStringConst(node->string_lit.value));
			case AstNodeKind::IDENT_EXPR:
				return genIdentExpr(node);
			case AstNodeKind::BINARY_EXPR:
				return genBinaryExpr(node);
			case AstNodeKind::UNARY_EXPR:
				return genUnaryExpr(node);
			case AstNodeKind::CALL_EXPR:
				return genCallExpr(node);
			case AstNodeKind::INDEX_EXPR:
				return genIndexExpr(node);
			case AstNodeKind::MEMBER_EXPR:{
				llvm::Value* ptr=genMemberExpr(node);
				if(!ptr)return nullptr;
				if(ptr->getType()->isPointerTy())
					return b.CreateLoad(resolveExprType(node),ptr);
				return ptr;
			}
			case AstNodeKind::ARRAY_LIT:
				return genArrayLit(node);
			case AstNodeKind::CAST_EXPR:
				return genCastExpr(node);
			case AstNodeKind::ASSIGN_EXPR:
				return genAssignExpr(node);
			case AstNodeKind::SIZEOF_EXPR:{
				resolveMioTypeNames(node->sizeof_expr.target_type);
				llvm::Type* ty=convertType(node->sizeof_expr.target_type);
				uint64_t sz=mod->getDataLayout().getTypeAllocSize(ty);
				return llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),sz);
			}
			case AstNodeKind::LITERAL_OP_EXPR:{
				AstNode* fn=node->literal_op.resolved_func;
				if(!fn)return nullptr;
				string fname=node->literal_op.resolved_mangled_name;
				if(fname.empty())fname=fn->func_def.name;
				llvm::Function* callee=nullptr;
				auto fdit=funcDecls.find(fname);
				if(fdit!=funcDecls.end())callee=fdit->second;
				if(!callee)callee=mod->getFunction(fname);
				if(!callee){
					string mangled="global::"+fname;
					callee=mod->getFunction(mangled);
					if(callee)funcDecls[mangled]=callee;
				}
				if(!callee){
					error(node->line,node->col,"internal error: literal operator function '"+fname+"' not found in module");
					return nullptr;
				}
				llvm::Value* arg=genExpr(node->literal_op.operand);
				if(!arg)return nullptr;
				llvm::Type* expectedType=nullptr;
				if(callee->arg_size()>0)expectedType=callee->getArg(0)->getType();
				if(expectedType&&arg->getType()!=expectedType){
					if(expectedType->isPointerTy()&&arg->getType()->isPointerTy()){
						arg=b.CreateBitCast(arg,expectedType);
					}else{
						error(node->line,node->col,"type mismatch in literal operator argument");
						return nullptr;
					}
				}
				return b.CreateCall(callee,{arg});
			}
			default:
				error(node->line,node->col,"internal error: unsupported expression kind");
				return nullptr;
		}
	}
	llvm::Value* genStringRef(llvm::Constant* gv){
		return b.CreateGEP(llvm::Type::getInt8Ty(ctx),gv,{llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),0),llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),0)});
	}
	llvm::Value* genIdentExpr(AstNode* node){
		if(!node)return nullptr;
		string name=node->ident.name;
		string ns=node->ident.namespace_name;
		if(ns=="::"){
			auto git=globalVars.find(name);
			if(git!=globalVars.end()){
				llvm::Type* ty=git->second->getValueType();
				if(ty->isArrayTy())return git->second;
				return b.CreateLoad(ty,git->second,name);
			}
			error(node->line,node->col,"internal error: undefined global variable '"+name+"'");
			return nullptr;
		}
		if(!ns.empty()){
			string fullName=ns+"::"+name;
			
			auto it=locals.find(fullName);
			if(it!=locals.end()){
				auto mit=localMioTypes.find(fullName);
				if(mit!=localMioTypes.end()&&(mit->second->kind==MioTypeKind::REFERENCE||mit->second->kind==MioTypeKind::RVALUE_REFERENCE)){
					llvm::Value* ptr=b.CreateLoad(it->second->getAllocatedType(),it->second);
					return b.CreateLoad(convertType(mit->second->base_type),ptr);
				}
				llvm::Type* ty=it->second->getAllocatedType();
				return b.CreateLoad(ty,it->second,fullName);
			}
			
			auto git=globalVars.find(fullName);
			if(git!=globalVars.end()){
				llvm::Type* ty=git->second->getValueType();
				return b.CreateLoad(ty,git->second,fullName);
			}
			
			auto fit=funcDecls.find(fullName);
			if(fit!=funcDecls.end())return fit->second;
			error(node->line,node->col,"internal error: undefined variable '"+fullName+"'");
			return nullptr;
		}
		auto it=locals.find(name);
		if(it!=locals.end()){
			auto mit=localMioTypes.find(name);
			if(mit!=localMioTypes.end()&&(mit->second->kind==MioTypeKind::REFERENCE||mit->second->kind==MioTypeKind::RVALUE_REFERENCE)){
				llvm::Value* ptr=b.CreateLoad(it->second->getAllocatedType(),it->second);
				return b.CreateLoad(convertType(mit->second->base_type),ptr);
			}
			llvm::Type* ty=it->second->getAllocatedType();
			if(ty->isArrayTy())return it->second;
			return b.CreateLoad(ty,it->second,name);
		}
		auto git=globalVars.find(name);
		if(git!=globalVars.end()){
			llvm::Type* ty=git->second->getValueType();
			if(ty->isArrayTy())return git->second;
			return b.CreateLoad(ty,git->second,name);
		}
		auto fit=funcDecls.find(name);
		if(fit!=funcDecls.end())return fit->second;
		llvm::GlobalVariable* gv=nullptr;
		string foundName=findInImportedNs(name,globalVars,gv);
		if(!foundName.empty()){
			llvm::Type* ty=gv->getValueType();
			if(ty->isArrayTy())return gv;
			return b.CreateLoad(ty,gv,foundName);
		}
		
		llvm::Function* fn=nullptr;
		foundName=findInImportedNs(name,funcDecls,fn);
		if(!foundName.empty())return fn;
		error(node->line,node->col,"internal error: undefined variable '"+name+"'");
		return nullptr;
	}
	llvm::Value* genBinaryExpr(AstNode* node){
		if(!node||!node->binary.left||!node->binary.right){
			error(node?node->line:0,node?node->col:0,"null operand in binary expression");
			return nullptr;
		}
		if(!node->binary.resolved_op_method.empty()){
			llvm::Function* callee=funcDecls[node->binary.resolved_op_method];
			if(!callee){
				error(node->line,node->col,"internal error: operator method '"+node->binary.resolved_op_method+"' not found");
				return nullptr;
			}
			std::vector<llvm::Value*> args;
			llvm::Value* thisPtr=genLValue(node->binary.left);
			if(!thisPtr)thisPtr=genExpr(node->binary.left);
			if(thisPtr){
				auto* calleeThisTy=callee->getFunctionType()->getParamType(0);
				if(thisPtr->getType()!=calleeThisTy){
					if(thisPtr->getType()->isPointerTy()&&calleeThisTy->isPointerTy()){
						thisPtr=b.CreateBitCast(thisPtr,calleeThisTy);
					}else if(thisPtr->getType()->isPointerTy()&&calleeThisTy->isStructTy()){
						thisPtr=b.CreateLoad(calleeThisTy,thisPtr);
					}else if(auto* ai=llvm::dyn_cast<llvm::AllocaInst>(thisPtr)){
						thisPtr=b.CreateLoad(ai->getAllocatedType(),thisPtr);
					}
				}else if(auto* ai=llvm::dyn_cast<llvm::AllocaInst>(thisPtr)){
					if(ai->getAllocatedType()->isPointerTy()){
						thisPtr=b.CreateLoad(ai->getAllocatedType(),thisPtr);
					}
				}
			}
			args.push_back(thisPtr);
			llvm::Value* r=genExpr(node->binary.right);
			if(r){
				llvm::Type* paramTy=callee->getFunctionType()->getParamType(1);
				if(r->getType()!=paramTy)r=genCastValue(r,paramTy,node->binary.right);
				args.push_back(r);
			}
			return b.CreateCall(callee,args);
		}
		if(node->binary.op==TOK_AND||node->binary.op==TOK_OR){
			bool isAnd=node->binary.op==TOK_AND;
			llvm::Value* lhs=genCond(node->binary.left);
			llvm::BasicBlock* lhsBB=b.GetInsertBlock();
			llvm::Function* fn=lhsBB->getParent();
			llvm::BasicBlock* rhsBB=llvm::BasicBlock::Create(ctx,isAnd?"and.rhs":"or.rhs",fn);
			llvm::BasicBlock* mergeBB=llvm::BasicBlock::Create(ctx,isAnd?"and.end":"or.end",fn);
			if(isAnd)b.CreateCondBr(lhs,rhsBB,mergeBB);
			else b.CreateCondBr(lhs,mergeBB,rhsBB);
			b.SetInsertPoint(rhsBB);
			curBB=rhsBB;
			llvm::Value* rhs=genCond(node->binary.right);
			llvm::BasicBlock* rhsEnd=b.GetInsertBlock();
			b.CreateBr(mergeBB);
			b.SetInsertPoint(mergeBB);
			curBB=mergeBB;
			auto* result=b.CreatePHI(llvm::Type::getInt1Ty(ctx),2);
			result->addIncoming(llvm::ConstantInt::get(llvm::Type::getInt1Ty(ctx),isAnd?0:1),lhsBB);
			result->addIncoming(rhs,rhsEnd);
			return result;
		}
		llvm::Value* l=genExpr(node->binary.left);
		llvm::Value* r=genExpr(node->binary.right);
		if(!l){
			error(node->line,node->col,"failed to generate left operand of binary expression");
			return nullptr;
		}
		if(!r){
			error(node->line,node->col,"failed to generate right operand of binary expression");
			return nullptr;
		}
		llvm::Type* lt=l->getType();
		llvm::Type* rt=r->getType();
		bool isFloat=lt->isFloatingPointTy()||rt->isFloatingPointTy();
		bool isUnsigned=false;
		isUnsigned=isUnsignedMioType(node->binary.left->type);
		if(isFloat){
			if(!lt->isFloatingPointTy())l=genCastValue(l,rt,node->binary.left);
			if(!rt->isFloatingPointTy())r=genCastValue(r,lt,node->binary.right);
			if(lt!=rt)r=genCastValue(r,lt,node->binary.right);
		}else if(lt->isPointerTy()&&rt->isPointerTy()){
			if(lt!=rt)r=b.CreatePointerCast(r,lt);
		}else if(lt->isIntegerTy()&&rt->isIntegerTy()){
			if(lt->getIntegerBitWidth()<rt->getIntegerBitWidth())l=genCastValue(l,rt,node->binary.left);
			else r=genCastValue(r,lt,node->binary.right);
		}
		switch(node->binary.op){
			case TOK_PLUS:
				if(lt->isPointerTy()&&rt->isIntegerTy()){
					llvm::Type* elemTy=llvm::Type::getInt8Ty(ctx);
					MioType* lmt=resolveExprMioType(node->binary.left);
					if(lmt&&lmt->kind==MioTypeKind::POINTER&&lmt->base_type&&lmt->base_type->kind!=MioTypeKind::VOID)
						elemTy=convertType(lmt->base_type);
					return b.CreateGEP(elemTy,l,r);
				}
				if(lt->isIntegerTy()&&rt->isPointerTy()){
					llvm::Type* elemTy=llvm::Type::getInt8Ty(ctx);
					MioType* rmt=resolveExprMioType(node->binary.right);
					if(rmt&&rmt->kind==MioTypeKind::POINTER&&rmt->base_type&&rmt->base_type->kind!=MioTypeKind::VOID)
						elemTy=convertType(rmt->base_type);
					return b.CreateGEP(elemTy,r,l);
				}
				return isFloat?b.CreateFAdd(l,r):b.CreateAdd(l,r);
			case TOK_MINUS:
				if(lt->isPointerTy()&&rt->isIntegerTy()){
					llvm::Type* elemTy=llvm::Type::getInt8Ty(ctx);
					MioType* lmt=resolveExprMioType(node->binary.left);
					if(lmt&&lmt->kind==MioTypeKind::POINTER&&lmt->base_type&&lmt->base_type->kind!=MioTypeKind::VOID)
						elemTy=convertType(lmt->base_type);
					return b.CreateGEP(elemTy,l,b.CreateNeg(r));
				}
				if(lt->isPointerTy()&&rt->isPointerTy()){
					l=b.CreatePtrToInt(l,llvm::Type::getInt64Ty(ctx));
					r=b.CreatePtrToInt(r,llvm::Type::getInt64Ty(ctx));
					llvm::Type* elemTy=llvm::Type::getInt8Ty(ctx);
					MioType* lmt=resolveExprMioType(node->binary.left);
					if(lmt&&lmt->kind==MioTypeKind::POINTER&&lmt->base_type&&lmt->base_type->kind!=MioTypeKind::VOID)
						elemTy=convertType(lmt->base_type);
					uint64_t elemSize=mod->getDataLayout().getTypeAllocSize(elemTy);
					return b.CreateSDiv(b.CreateSub(l,r),llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),elemSize));
				}
				return isFloat?b.CreateFSub(l,r):b.CreateSub(l,r);
			case TOK_STAR:
				return isFloat?b.CreateFMul(l,r):b.CreateMul(l,r);
			case TOK_SLASH:
				return isFloat?b.CreateFDiv(l,r):(isUnsigned?b.CreateUDiv(l,r):b.CreateSDiv(l,r));
			case TOK_PERCENT:
				return isFloat?b.CreateFRem(l,r):(isUnsigned?b.CreateURem(l,r):b.CreateSRem(l,r));
			case TOK_EQ:
				if(lt->isPointerTy()&&rt->isIntegerTy()){l=b.CreatePtrToInt(l,rt);return b.CreateICmpEQ(l,r);}
				if(lt->isIntegerTy()&&rt->isPointerTy()){r=b.CreatePtrToInt(r,lt);return b.CreateICmpEQ(l,r);}
				return isFloat?b.CreateFCmpOEQ(l,r):b.CreateICmpEQ(l,r);
			case TOK_NEQ:
				if(lt->isPointerTy()&&rt->isIntegerTy()){l=b.CreatePtrToInt(l,rt);return b.CreateICmpNE(l,r);}
				if(lt->isIntegerTy()&&rt->isPointerTy()){r=b.CreatePtrToInt(r,lt);return b.CreateICmpNE(l,r);}
				return isFloat?b.CreateFCmpONE(l,r):b.CreateICmpNE(l,r);
			case TOK_LT:
				if(lt->isPointerTy()&&rt->isIntegerTy()){l=b.CreatePtrToInt(l,rt);return b.CreateICmpSLT(l,r);}
				if(lt->isIntegerTy()&&rt->isPointerTy()){r=b.CreatePtrToInt(r,lt);return b.CreateICmpSLT(l,r);}
				if(isFloat)return b.CreateFCmpOLT(l,r);
				return isUnsigned?b.CreateICmpULT(l,r):b.CreateICmpSLT(l,r);
			case TOK_GT:
				if(lt->isPointerTy()&&rt->isIntegerTy()){l=b.CreatePtrToInt(l,rt);return b.CreateICmpSGT(l,r);}
				if(lt->isIntegerTy()&&rt->isPointerTy()){r=b.CreatePtrToInt(r,lt);return b.CreateICmpSGT(l,r);}
				if(isFloat)return b.CreateFCmpOGT(l,r);
				return isUnsigned?b.CreateICmpUGT(l,r):b.CreateICmpSGT(l,r);
			case TOK_LTE:
				if(lt->isPointerTy()&&rt->isIntegerTy()){l=b.CreatePtrToInt(l,rt);return b.CreateICmpSLE(l,r);}
				if(lt->isIntegerTy()&&rt->isPointerTy()){r=b.CreatePtrToInt(r,lt);return b.CreateICmpSLE(l,r);}
				if(isFloat)return b.CreateFCmpOLE(l,r);
				return isUnsigned?b.CreateICmpULE(l,r):b.CreateICmpSLE(l,r);
			case TOK_GTE:
				if(lt->isPointerTy()&&rt->isIntegerTy()){l=b.CreatePtrToInt(l,rt);return b.CreateICmpSGE(l,r);}
				if(lt->isIntegerTy()&&rt->isPointerTy()){r=b.CreatePtrToInt(r,lt);return b.CreateICmpSGE(l,r);}
				if(isFloat)return b.CreateFCmpOGE(l,r);
				return isUnsigned?b.CreateICmpUGE(l,r):b.CreateICmpSGE(l,r);
			case TOK_BIT_AND:
				return b.CreateAnd(l,r);
			case TOK_BIT_OR:
				return b.CreateOr(l,r);
			case TOK_BIT_XOR:
				return b.CreateXor(l,r);
			case TOK_LSHIFT:
				return b.CreateShl(l,r);
			case TOK_RSHIFT:
				return b.CreateAShr(l,r);
			default:
				error(node->line,node->col,"internal error: unsupported binary operator");
				return nullptr;
		}
	}
	llvm::Value* genUnaryExpr(AstNode* node){
		if(!node||!node->unary.operand){
			error(node?node->line:0,node?node->col:0,"null operand in unary expression");
			return nullptr;
		}
		switch(node->unary.op){
			case TOK_STAR:{
				llvm::Value* op=genExpr(node->unary.operand);
				if(!op){
					error(node->line,node->col,"failed to generate operand of dereference");
					return nullptr;
				}
				if(op->getType()->isPointerTy()){
					MioType* operandMio=resolveExprMioType(node->unary.operand);
					if(operandMio&&operandMio->kind==MioTypeKind::POINTER&&operandMio->base_type){
						llvm::Type* elemTy=convertType(operandMio->base_type);
						return b.CreateLoad(elemTy,op);
					}
					llvm::Type* elemTy=resolveExprType(node->unary.operand);
					return b.CreateLoad(elemTy,op);
				}
				return op;
			}
			case TOK_BIT_AND:{
				llvm::Value* ptr=genLValue(node->unary.operand);
				if(!ptr){
					error(node->line,node->col,"failed to generate operand of address-of");
					return nullptr;
				}
				return ptr;
			}
			case TOK_MINUS:{
				llvm::Value* op=genExpr(node->unary.operand);
				if(!op){
					error(node->line,node->col,"failed to generate operand of unary minus");
					return nullptr;
				}
				if(op->getType()->isFloatingPointTy())return b.CreateFNeg(op);
				return b.CreateNeg(op);
			}
			case TOK_NOT:{
				llvm::Value* op=genExpr(node->unary.operand);
				if(!op){
					error(node->line,node->col,"failed to generate operand of logical not");
					return nullptr;
				}
				if(!op->getType()->isIntegerTy(1))
					op=b.CreateICmpNE(op,llvm::ConstantInt::get(op->getType(),0));
				return b.CreateNot(op);
			}
			case TOK_BIT_NOT:{
				llvm::Value* op=genExpr(node->unary.operand);
				if(!op){
					error(node->line,node->col,"failed to generate operand of bitwise not");
					return nullptr;
				}
				return b.CreateNot(op);
			}
			default:
				return genExpr(node->unary.operand);
		}
	}
	llvm::Value* genCallExpr(AstNode* node){
		if(!node||!node->call.callee){
			error(node?node->line:0,node?node->col:0,"null callee in function call");
			return nullptr;
		}
		string calleeName;
		llvm::Value* calleeVal=nullptr;
		bool isVirtualCall=false;
		int vtableIndex=-1;
		string virtualClassName;
		
		if(node->call.callee->kind==AstNodeKind::IDENT_EXPR){
			calleeName=node->call.callee->ident.name;
			string ns=node->call.callee->ident.namespace_name;
			if(!ns.empty()&&ns!="::")
				calleeName=ns+"::"+calleeName;
			if(!node->call.template_args.empty()){
				error(node->line,node->col,"internal error: unresolved template arguments in call to '"+calleeName+"'");
				return nullptr;
			}
			if(!node->call.resolved_op_method.empty()&&!classTypes.count(calleeName)){
				llvm::Function* opFunc=nullptr;
				auto fdit=funcDecls.find(node->call.resolved_op_method);
				if(fdit!=funcDecls.end())opFunc=llvm::dyn_cast<llvm::Function>(fdit->second);
				if(!opFunc)opFunc=mod->getFunction(node->call.resolved_op_method);
				if(!opFunc){
					error(node->line,node->col,"internal error: operator() method '"+node->call.resolved_op_method+"' not found");
					return nullptr;
				}
				llvm::Value* thisPtr=genLValue(node->call.callee);
				if(!thisPtr)thisPtr=genExpr(node->call.callee);
				if(!thisPtr){
					error(node->line,node->col,"internal error: cannot get 'this' pointer for operator()");
					return nullptr;
				}
				llvm::Type* expectedThisTy=opFunc->getArg(0)->getType();
				if(auto* ai=llvm::dyn_cast<llvm::AllocaInst>(thisPtr)){
					if(ai->getAllocatedType()->isPointerTy())
						thisPtr=b.CreateLoad(ai->getAllocatedType(),thisPtr);
				}
				if(thisPtr->getType()!=expectedThisTy)
					thisPtr=b.CreateBitCast(thisPtr,expectedThisTy);
				std::vector<llvm::Value*> args;
				args.push_back(thisPtr);
				for(auto* a:node->call.args){
					llvm::Value* av=genExpr(a);
					if(av)args.push_back(av);
				}
				for(size_t i=args.size()-node->call.args.size();i<args.size();i++){
					size_t paramIdx=i;
					if(paramIdx<opFunc->arg_size()){
						llvm::Type* paramTy=opFunc->getArg(paramIdx)->getType();
						if(args[i]->getType()!=paramTy)
							args[i]=genCastValue(args[i],paramTy,node->call.args[i-1]);
					}
				}
				return b.CreateCall(opFunc,args);
			}
			auto fit=funcDecls.find(calleeName);
			if(fit!=funcDecls.end())calleeVal=fit->second;
			if(!calleeVal){
				calleeVal=mod->getFunction(calleeName);
				if(calleeVal)funcDecls[calleeName]=llvm::cast<llvm::Function>(calleeVal);
			}
			
			if(!calleeVal&&classTypes.count(calleeName)){
				if(!node->call.resolved_op_method.empty()){
					auto ctorIt=funcDecls.find(node->call.resolved_op_method);
					llvm::Function* resolvedCtor=nullptr;
					if(ctorIt!=funcDecls.end())resolvedCtor=llvm::dyn_cast<llvm::Function>(ctorIt->second);
					if(!resolvedCtor)resolvedCtor=mod->getFunction(node->call.resolved_op_method);
					if(resolvedCtor){
						funcDecls[node->call.resolved_op_method]=resolvedCtor;
						auto* st=classTypes[calleeName];
						auto* alloca=createEntryAlloca(curFn,calleeName+"_tmp",st);
						std::vector<llvm::Value*> args;
						args.push_back(alloca);
						for(unsigned i=0;i<node->call.args.size();i++){
							llvm::Value* av=genExpr(node->call.args[i]);
							if(!av){
								error(node->line,node->col,"failed to generate constructor argument");
								return nullptr;
							}
							if(i+1<resolvedCtor->arg_size()){
								llvm::Type* paramTy=resolvedCtor->getFunctionType()->getParamType(i+1);
								if(av->getType()!=paramTy)av=genCastValue(av,paramTy,node->call.args[i]);
							}
							args.push_back(av);
						}
						b.CreateCall(resolvedCtor,args);
						return b.CreateLoad(st,alloca);
					}
				}
			}
			
			if(!calleeVal&&classTypes.count(calleeName)){
				string className=calleeName;
				auto pos=calleeName.rfind("::");
				if(pos!=string::npos)className=calleeName.substr(pos+2);
				string ctorName=calleeName+"::"+className;
				unsigned expectedArgs=1+node->call.args.size();
				llvm::Function* ctor=nullptr;
				std::vector<llvm::Function*> candidates;
				for(auto& f:mod->functions()){
					string fnName=f.getName().str();
					if(fnName==ctorName||fnName.rfind(ctorName,0)==0){
						if(f.arg_size()==expectedArgs){
							candidates.push_back(&f);
						}
					}
				}
				if(candidates.size()>1){
					std::vector<llvm::Type*> argTypes;
					for(auto* a:node->call.args){
						llvm::Value* av=genExpr(a);
						if(av)argTypes.push_back(av->getType());
						else argTypes.push_back(nullptr);
					}
					
					
					for(auto* cand:candidates){
						bool match=true;
						for(unsigned i=0;i<argTypes.size()&&i<cand->arg_size()-1;i++){
							llvm::Type* paramTy=cand->getFunctionType()->getParamType(i+1);
							if(argTypes[i]&&argTypes[i]!=paramTy){
								if(argTypes[i]->isPointerTy()&&paramTy->isPointerTy()){
									continue;
								}
								match=false;
								break;
							}
						}
						if(match){
							if(ctor){
								error(node->line,node->col,"internal error: ambiguous constructor call for '"+ctorName+"' with "+std::to_string(expectedArgs-1)+" argument(s)");
								return nullptr;
							}
							ctor=cand;
						}
					}
					
					
					if(!ctor){
						ctor=candidates[0];
					}
				}else if(candidates.size()==1){
					ctor=candidates[0];
				}
				
				if(!ctor){
					error(node->line,node->col,"internal error: no matching constructor for '"+ctorName+"' with "+std::to_string(expectedArgs-1)+" argument(s)");
					return nullptr;
				}
				
				funcDecls[ctor->getName().str()]=ctor;
			auto* st=classTypes[calleeName];
			auto* alloca=createEntryAlloca(curFn,calleeName+"_tmp",st);
			std::vector<llvm::Value*> args;
			args.push_back(alloca);
			for(unsigned i=0;i<node->call.args.size();i++){
					llvm::Value* av=genExpr(node->call.args[i]);
					if(!av){
						error(node->line,node->col,"failed to generate constructor argument");
						return nullptr;
					}
					if(i+1<ctor->arg_size()){
						llvm::Type* paramTy=ctor->getFunctionType()->getParamType(i+1);
						if(av->getType()!=paramTy)av=genCastValue(av,paramTy,node->call.args[i]);
					}
					args.push_back(av);
				}
				
				b.CreateCall(ctor,args);
				return b.CreateLoad(st,alloca);
			}
			
			if(!calleeVal){
				auto lit=locals.find(calleeName);
				if(lit!=locals.end()){
					auto mite=localMioTypes.find(calleeName);
					if(mite!=localMioTypes.end()&&mite->second->kind==MioTypeKind::FUNC){
						calleeVal=b.CreateLoad(lit->second->getAllocatedType(),lit->second);
					}
				}
				if(!calleeVal){
					auto gvit=globalVars.find(calleeName);
					if(gvit!=globalVars.end()){
						llvm::Value* gv=gvit->second;
						llvm::Type* gvTy=gv->getType();
						if(gvTy->isPointerTy()){
							calleeVal=b.CreateLoad(gvTy,gv);
						}
					}
				}
				if(!calleeVal){
					error(node->line,node->col,"internal error: undefined function '"+calleeName+"'");
					return nullptr;
				}
			}
		}else if(node->call.callee->kind==AstNodeKind::MEMBER_EXPR){
			auto* base=node->call.callee->member.base;
			string method=node->call.callee->member.member;
			string className;
			MioType* mt0=base->type;
			while(mt0&&(mt0->kind==MioTypeKind::POINTER||mt0->kind==MioTypeKind::REFERENCE||mt0->kind==MioTypeKind::RVALUE_REFERENCE)){
				mt0=mt0->base_type;
			}
			if(mt0&&(mt0->kind==MioTypeKind::CLASS||mt0->kind==MioTypeKind::UNION||mt0->kind==MioTypeKind::ENUM)&&!mt0->name.empty()){
				className=mt0->name;
			}
			else if(base->kind==AstNodeKind::IDENT_EXPR){
				if(base->ident.name=="this"&&!currentClassName.empty()){
					className=currentClassName;
				}else if(classTypes.count(base->ident.name)>0){
					className=base->ident.name;
				}
			}
			if(!className.empty()){
			auto vit=classVTableOrder.find(className);
				if(vit!=classVTableOrder.end()){
					for(size_t i=0;i<vit->second.size();i++){
						if(vit->second[i]==method){
							isVirtualCall=true;
							virtualClassName=className;
							vtableIndex=(int)i;
							
							break;
						}
					}
				}
				
				if(!isVirtualCall){
					string mangledName=className+"::"+method;
					auto fit=funcDecls.find(mangledName);
					if(fit!=funcDecls.end())calleeVal=fit->second;
					if(!calleeVal){
						string baseClass=className;
						auto bit=classBaseMap.find(baseClass);
						while(bit!=classBaseMap.end()){
							baseClass=bit->second;
							string baseMangled=baseClass+"::"+method;
							auto bfit=funcDecls.find(baseMangled);
							if(bfit!=funcDecls.end()){
								calleeVal=bfit->second;
								break;
							}
							bit=classBaseMap.find(baseClass);
						}
					}
				}
				if(!calleeVal&&!isVirtualCall){
					error(node->line,node->col,"internal error: method '"+method+"' not found in class '"+className+"'");
					return nullptr;
				}
				if(isVirtualCall){
					llvm::Value* thisPtr=genLValue(base);
					if(!thisPtr){
						thisPtr=genExpr(base);
					}
					if(!thisPtr){
						error(node->line,node->col,"internal error: cannot get 'this' pointer for virtual call");
						return nullptr;
					}
										if(auto* ai=llvm::dyn_cast<llvm::AllocaInst>(thisPtr)){
						if(ai->getAllocatedType()->isPointerTy()){
							thisPtr=b.CreateLoad(ai->getAllocatedType(),thisPtr);
						}
					}
					auto* st=classTypes[virtualClassName];
					if(!st){
						error(node->line,node->col,"internal error: class type '"+virtualClassName+"' not found for virtual dispatch");
						return nullptr;
					}
					auto* vtablePtrPtr=b.CreateGEP(st,thisPtr,{
						llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),0),
						llvm::ConstantInt::get(llvm::Type::getInt32Ty(ctx),0)
					});
					auto* vtablePtr=b.CreateLoad(llvm::PointerType::get(ctx,0),vtablePtrPtr);
										auto* vtableTy=classVTableTypes[virtualClassName];
					if(!vtableTy){
						error(node->line,node->col,"internal error: vtable type for '"+virtualClassName+"' not found");
						return nullptr;
					}
					auto* fnPtrPtr=b.CreateGEP(vtableTy,vtablePtr,{
						llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),0),
						llvm::ConstantInt::get(llvm::Type::getInt32Ty(ctx),(unsigned)vtableIndex)
					});
					auto* fnPtr=b.CreateLoad(llvm::PointerType::get(ctx,0),fnPtrPtr);
										llvm::FunctionType* ft=nullptr;
					auto ftit=classVTableFuncTypes.find(virtualClassName);
					if(ftit!=classVTableFuncTypes.end()&&(unsigned)vtableIndex<ftit->second.size()){
						ft=ftit->second[(unsigned)vtableIndex];
					}
					if(!ft){
						error(node->line,node->col,"internal error: virtual function type not found for '"+virtualClassName+"'["+std::to_string(vtableIndex)+"]");
						return nullptr;
					}
										std::vector<llvm::Value*> args;
					args.push_back(thisPtr);
					for(auto* a:node->call.args){
						llvm::Value* av=genExpr(a);
						if(av)args.push_back(av);
					}
					return b.CreateCall(ft,fnPtr,args);
				}
				if(calleeVal){
					auto* fn=llvm::dyn_cast<llvm::Function>(calleeVal);
					if(fn&&!fn->arg_empty()&&fn->getArg(0)->getType()->isPointerTy()){
						bool isStaticMethod=false;
						string mangledMethodName=className+"::"+method;
						auto fdm=funcDefMap.find(mangledMethodName);
						if(fdm==funcDefMap.end()){
							string baseClass=className;
							auto bit=classBaseMap.find(baseClass);
							while(bit!=classBaseMap.end()){
								baseClass=bit->second;
								string baseMangled=baseClass+"::"+method;
								fdm=funcDefMap.find(baseMangled);
								if(fdm!=funcDefMap.end())break;
								bit=classBaseMap.find(baseClass);
							}
						}
						if(fdm!=funcDefMap.end()){
							isStaticMethod=fdm->second->func_def.is_static;
						}
						if(!isStaticMethod){
						llvm::Value* thisPtr=genLValue(base);
						if(!thisPtr)thisPtr=genExpr(base);
						std::vector<llvm::Value*> args;
						if(thisPtr){
							llvm::Type* expectedThisTy=fn->getArg(0)->getType();
							if(auto* ai=llvm::dyn_cast<llvm::AllocaInst>(thisPtr)){
								if(ai->getAllocatedType()->isPointerTy()){
									thisPtr=b.CreateLoad(ai->getAllocatedType(),thisPtr);
								}
								if(thisPtr->getType()!=expectedThisTy)
									thisPtr=b.CreateBitCast(thisPtr,expectedThisTy);
								args.push_back(thisPtr);
							}else if(thisPtr->getType()==expectedThisTy){
								args.push_back(thisPtr);
							}else{
								if(thisPtr->getType()!=expectedThisTy)
									thisPtr=b.CreateBitCast(thisPtr,expectedThisTy);
								args.push_back(thisPtr);
							}
						}
						for(auto* a:node->call.args){
							llvm::Value* av=genExpr(a);
							if(av)args.push_back(av);
						}
						size_t argOffset=args.size()-node->call.args.size();
						for(size_t i=argOffset;i<args.size();i++){
							size_t paramIdx=i;
							if(paramIdx<fn->arg_size()){
								llvm::Type* paramTy=fn->getArg(paramIdx)->getType();
								if(args[i]->getType()!=paramTy)
									args[i]=genCastValue(args[i],paramTy,node->call.args[i-argOffset]);
							}else if(fn->isVarArg()){
								llvm::Type* at=args[i]->getType();
								if(at->isIntegerTy()){
									unsigned bw=at->getIntegerBitWidth();
									if(bw<32)args[i]=b.CreateSExt(args[i],llvm::Type::getInt32Ty(ctx));
								}else if(at->isFloatTy()){
									args[i]=b.CreateFPExt(args[i],llvm::Type::getDoubleTy(ctx));
								}
							}
						}
						return b.CreateCall(fn,args);
						}else{
							std::vector<llvm::Value*> args;
							for(auto* a:node->call.args){
								llvm::Value* av=genExpr(a);
								if(av)args.push_back(av);
							}
							for(size_t i=0;i<args.size()&&i<fn->arg_size();i++){
								llvm::Type* paramTy=fn->getArg(i)->getType();
								if(args[i]->getType()!=paramTy)
									args[i]=genCastValue(args[i],paramTy,node->call.args[i]);
							}
							return b.CreateCall(fn,args);
						}
					}
				}
			}
		}
		if(!calleeVal){
			calleeVal=genExpr(node->call.callee);
			if(!calleeVal){
				error(node->line,node->col,"internal error: cannot resolve call target");
				return nullptr;
			}
		}
		auto* fn=llvm::dyn_cast<llvm::Function>(calleeVal);
		if(!fn){
			llvm::FunctionType* ft=nullptr;
			if(node->call.callee->type&&node->call.callee->type->kind==MioTypeKind::FUNC){
				auto* calleeMio=node->call.callee->type;
				llvm::Type* ret=convertType(calleeMio->base_type,node);
				if(calleeMio->base_type&&calleeMio->base_type->kind==MioTypeKind::FUNC)
					ret=llvm::PointerType::get(ctx,0);
				std::vector<llvm::Type*> paramTys;
				for(auto* p:calleeMio->param_types)paramTys.push_back(convertType(p,node));
				ft=llvm::FunctionType::get(ret,paramTys,false);
			}else{
				ft=llvm::dyn_cast<llvm::FunctionType>(calleeVal->getType());
			}
			if(!ft){
				error(node->line,node->col,"internal error: called value is not a function");
				return nullptr;
			}
			std::vector<llvm::Value*> args;
			for(size_t i=0;i<node->call.args.size();i++){
				llvm::Value* av=genExpr(node->call.args[i]);
				if(!av){
					error(node->line,node->col,"failed to generate argument");
					return nullptr;
				}
				if(i>=ft->getNumParams()&&ft->isVarArg()){
					llvm::Type* at=av->getType();
					if(at->isIntegerTy()){
						unsigned bw=at->getIntegerBitWidth();
						if(bw<32)av=b.CreateSExt(av,llvm::Type::getInt32Ty(ctx));
					}else if(at->isFloatTy()){
						av=b.CreateFPExt(av,llvm::Type::getDoubleTy(ctx));
					}
				}
				args.push_back(av);
			}
			for(size_t i=0;i<args.size()&&i<ft->getNumParams();i++){
				llvm::Type* pTy=ft->getParamType(i);
				if(args[i]->getType()!=pTy)
					args[i]=genCastValue(args[i],pTy,node->call.args[i]);
			}
			return b.CreateCall(ft,calleeVal,args);
		}
		std::vector<llvm::Value*> args;
		for(size_t i=0;i<node->call.args.size();i++){
			llvm::Value* av=nullptr;
			if(i<fn->arg_size()){
				llvm::Type* paramTy=fn->getArg(i)->getType();
				MioType* argMio=resolveExprMioType(node->call.args[i]);
				if(paramTy->isPointerTy()&&argMio&&argMio->kind==MioTypeKind::ARRAY){
					llvm::Value* lv=genLValue(node->call.args[i]);
					if(lv){
						llvm::Type* arrTy=convertType(argMio);
						av=b.CreateGEP(arrTy,lv,{
							llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),0),
							llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),0)
						});
						if(av->getType()!=paramTy)av=b.CreateBitCast(av,paramTy);
					}
				}
			}
			if(!av)av=genExpr(node->call.args[i]);
			if(!av){
				error(node->line,node->col,"failed to generate argument "+std::to_string(i)+" of function call");
				return nullptr;
			}
			if(i<fn->arg_size()){
				llvm::Type* paramTy=fn->getArg(i)->getType();
				if(av->getType()!=paramTy)av=genCastValue(av,paramTy,node->call.args[i]);
			}else if(fn->isVarArg()){
				llvm::Type* at=av->getType();
				if(at->isIntegerTy()){
					unsigned bw=at->getIntegerBitWidth();
					if(bw<32)av=b.CreateSExt(av,llvm::Type::getInt32Ty(ctx));
				}else if(at->isFloatTy()){
					av=b.CreateFPExt(av,llvm::Type::getDoubleTy(ctx));
				}
			}
			args.push_back(av);
		}
		if(node->call.args.size()<fn->arg_size()){
			string lookupName=calleeName.empty()?fn->getName().str():calleeName;
			auto defIt=funcDefMap.find(lookupName);
			if(defIt==funcDefMap.end()&&!calleeName.empty()){
				defIt=funcDefMap.find(fn->getName().str());
			}
			if(defIt!=funcDefMap.end()){
				auto* funcDef=defIt->second;
				for(size_t i=node->call.args.size();i<funcDef->func_def.params.size()&&i<fn->arg_size();i++){
					if(funcDef->func_def.params[i].default_val){
						llvm::Value* dv=genExpr(funcDef->func_def.params[i].default_val);
						if(!dv){
							error(node->line,node->col,"failed to generate default value for parameter '"+funcDef->func_def.params[i].name+"'");
							return nullptr;
						}
						llvm::Type* paramTy=fn->getArg(i)->getType();
						if(dv->getType()!=paramTy)dv=genCastValue(dv,paramTy,funcDef->func_def.params[i].default_val);
						args.push_back(dv);
					}
				}
			}
		}
		return b.CreateCall(fn,args);
	}
	llvm::Value* genIndexExpr(AstNode* node){
		if(!node||!node->index_expr.base||!node->index_expr.index){
			error(node?node->line:0,node?node->col:0,"null operand in index expression");
			return nullptr;
		}
		if(!node->index_expr.resolved_op_method.empty()){
			llvm::Function* callee=funcDecls[node->index_expr.resolved_op_method];
			if(!callee){
				error(node->line,node->col,"internal error: operator[] function '"+node->index_expr.resolved_op_method+"' not found");
				return nullptr;
			}
			std::vector<llvm::Value*> args;
			llvm::Value* thisPtr=genLValue(node->index_expr.base);
			if(!thisPtr)thisPtr=genExpr(node->index_expr.base);
			if(thisPtr){
				auto* calleeThisTy=callee->getFunctionType()->getParamType(0);
				if(auto* ai=llvm::dyn_cast<llvm::AllocaInst>(thisPtr)){
					if(ai->getAllocatedType()->isPointerTy())
						thisPtr=b.CreateLoad(ai->getAllocatedType(),thisPtr);
				}
				if(thisPtr->getType()!=calleeThisTy){
					thisPtr=b.CreateBitCast(thisPtr,calleeThisTy);
				}
			}
			args.push_back(thisPtr);
			llvm::Value* idx=genExpr(node->index_expr.index);
			if(idx){
				llvm::Type* paramTy=callee->getFunctionType()->getParamType(1);
				if(idx->getType()!=paramTy)idx=genCastValue(idx,paramTy,node->index_expr.index);
				args.push_back(idx);
			}
			return b.CreateCall(callee,args);
		}
		MioType* baseMio=resolveExprMioType(node->index_expr.base);
		if(!baseMio){
			error(node->line,node->col,"internal error: cannot use operator[] on expression with unknown type");
			return nullptr;
		}
		
		if(baseMio->kind!=MioTypeKind::POINTER&&baseMio->kind!=MioTypeKind::ARRAY){
			error(node->line,node->col,"internal error: operator[] requires a pointer or class with operator[],but got '"+mio_type_str(baseMio)+"'");
			return nullptr;
		}
		
		
		llvm::Value* base=genExpr(node->index_expr.base);
		if(!base){
			error(node->line,node->col,"failed to generate base of index expression");
			return nullptr;
		}
		llvm::Value* idx=genExpr(node->index_expr.index);
		if(!idx){
			error(node->line,node->col,"failed to generate index of index expression");
			return nullptr;
		}
		llvm::Type* elemTy=resolveExprType(node);
		if(!idx->getType()->isIntegerTy(64)){
			if(idx->getType()->isIntegerTy()){
				auto* intTy=llvm::cast<llvm::IntegerType>(idx->getType());
				if(intTy->getBitWidth()<=32){
					idx=b.CreateZExt(idx,llvm::Type::getInt64Ty(ctx));
				}else{
					idx=b.CreateSExt(idx,llvm::Type::getInt64Ty(ctx));
				}
			}else{
				idx=b.CreateZExt(idx,llvm::Type::getInt64Ty(ctx));
			}
		}
		llvm::Value* ptr;
	if(baseMio->kind==MioTypeKind::ARRAY){
		if(auto* ai=llvm::dyn_cast<llvm::AllocaInst>(base)){
			llvm::Value* zero=llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),0);
			ptr=b.CreateGEP(ai->getAllocatedType(),base,{zero,idx});
		}else{
			ptr=b.CreateGEP(elemTy,base,idx);
		}
	}else{
		ptr=b.CreateGEP(elemTy,base,idx);
	}
	return b.CreateLoad(elemTy,ptr);
	}
	llvm::Value* genMemberExpr(AstNode* node){
		if(!node||!node->member.base){
			error(node?node->line:0,node?node->col:0,"null base in member expression");
			return nullptr;
		}
		if(node->member.base->kind==AstNodeKind::IDENT_EXPR){
			string baseName=node->member.base->ident.name;
			if(!node->member.base->ident.namespace_name.empty()&&node->member.base->ident.namespace_name!="::")
				baseName=node->member.base->ident.namespace_name+"::"+baseName;
			bool isEnum=enumNames.count(baseName)>0;
			if(!isEnum){
				for(auto& impNs:importedNamespaces){
					if(enumNames.count(impNs+"::"+baseName)){isEnum=true;break;}
				}
			}
			if(isEnum){
				auto evit=enumVariantValues.find(node->member.member);
				if(evit!=enumVariantValues.end())
					return llvm::ConstantInt::get(llvm::Type::getInt32Ty(ctx),evit->second);
			}
		}
		llvm::Value* base=genLValue(node->member.base);
		if(!base)base=genExpr(node->member.base);
		if(!base){
			error(node->line,node->col,"failed to generate base of member expression");
			return nullptr;
		}
		string className;
		if(node->member.base->type){
			if(node->member.base->type->kind==MioTypeKind::POINTER&&node->member.base->type->base_type){
				MioType* inner=node->member.base->type->base_type;
				if(!inner->name.empty())
					className=inner->name;
				else if(inner->kind==MioTypeKind::POINTER&&inner->base_type&&!inner->base_type->name.empty())
					className=inner->base_type->name;
			}else if(!node->member.base->type->name.empty())
				className=node->member.base->type->name;
		}
		if(className.empty()&&node->member.base->kind==AstNodeKind::IDENT_EXPR){
			if(node->member.base->ident.name=="this"&&!currentClassName.empty()){
				className=currentClassName;
			}else{
				auto mit=localMioTypes.find(node->member.base->ident.name);
				if(mit!=localMioTypes.end()&&mit->second){
					if(mit->second->kind==MioTypeKind::CLASS||mit->second->kind==MioTypeKind::UNION)
						className=mit->second->name;
					else if(mit->second->kind==MioTypeKind::POINTER&&mit->second->base_type&&(mit->second->base_type->kind==MioTypeKind::CLASS||mit->second->base_type->kind==MioTypeKind::UNION))
						className=mit->second->base_type->name;
				}
			}
		}
		string resolvedClassName=resolveClassName(className);
		if(!resolvedClassName.empty()&&classFieldIdx.count(resolvedClassName)){
			auto mit=classFieldIdx[resolvedClassName].find(node->member.member);
			if(mit==classFieldIdx[resolvedClassName].end()){
				error(node->line,node->col,"internal error: field '"+node->member.member+"' not found in class '"+className+"'");
				return nullptr;
			}
			unsigned idx=mit->second;
			auto sit=classTypes.find(resolvedClassName);
			llvm::StructType* st=sit!=classTypes.end()?sit->second:nullptr;
			if(!st){
				error(node->line,node->col,"internal error: class type '"+className+"' not found");
				return nullptr;
			}
			
			llvm::Value* ptr=base;
			bool loadedFromAlloca=false;
			if(auto* ai=llvm::dyn_cast<llvm::AllocaInst>(ptr)){
				if(ai->getAllocatedType()->isPointerTy()){
					ptr=b.CreateLoad(ai->getAllocatedType(),ptr);
					loadedFromAlloca=true;
				}
			}
			bool baseIsPointer=false;
			if(node->member.base->type&&node->member.base->type->kind==MioTypeKind::POINTER){
				bool alreadyDeref=loadedFromAlloca;
				if(node->member.base->kind==AstNodeKind::UNARY_EXPR
					&&node->member.base->unary.op==TOK_BIT_AND)alreadyDeref=true;
				if(!alreadyDeref){
					baseIsPointer=true;
				}
			}else if(node->member.base->kind==AstNodeKind::MEMBER_EXPR){
				string baseClassName;
				if(node->member.base->member.base->kind==AstNodeKind::IDENT_EXPR&&node->member.base->member.base->ident.name=="this"){
					baseClassName=currentClassName;
				}else if(node->member.base->member.base->type){
					if(node->member.base->member.base->type->kind==MioTypeKind::POINTER&&node->member.base->member.base->type->base_type)
						baseClassName=node->member.base->member.base->type->base_type->name;
					else
						baseClassName=node->member.base->member.base->type->name;
				}
				if(!baseClassName.empty()){
					string baseResolved=resolveClassName(baseClassName);
					auto ftit=classFieldTypes.find(baseResolved);
					if(ftit!=classFieldTypes.end()){
						auto fti=ftit->second.find(node->member.base->member.member);
						if(fti!=ftit->second.end()&&fti->second){
							baseIsPointer=(fti->second->kind==MioTypeKind::POINTER);
						}
					}
				}
			}
			if(baseIsPointer){
				if(ptr->getType()->isPointerTy()&&!ptr->getType()->isStructTy()){
					ptr=b.CreateLoad(llvm::PointerType::get(ctx,0),ptr);
				}
			}
		
		if(ptr->getType()->isPointerTy()){
			if(!ptr->getType()->isStructTy()){
				ptr=b.CreateBitCast(ptr,llvm::PointerType::get(ctx,0));
			}
			llvm::Value* idx0=llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),0);
			llvm::Value* idx1=llvm::ConstantInt::get(llvm::Type::getInt32Ty(ctx),idx);
			llvm::Value* gep=b.CreateGEP(st,ptr,{idx0,idx1});
			if(unionNames.count(resolvedClassName)){
				auto ftit=classFieldTypes.find(resolvedClassName);
				if(ftit!=classFieldTypes.end()){
					auto fti=ftit->second.find(node->member.member);
					if(fti!=ftit->second.end()){
						gep=b.CreateBitCast(gep,llvm::PointerType::get(ctx,0));
					}
				}
			}
			return gep;
		}else if(ptr->getType()->isStructTy()){
			error(node,"internal error: cannot get address of member '"+node->member.member+"' on class value");
			return nullptr;
			}else{
				error(node,"internal error: cannot access member '"+node->member.member+"' on value");
				return nullptr;
			}
		}
		error(node,"internal error: cannot access member '"+node->member.member+"' on type '"+className+"'");
		return nullptr;
	}
	llvm::Value* genArrayLit(AstNode* node){
		if(!node)return nullptr;
		llvm::Type* elemTy=nullptr;
		if(node->type&&node->type->kind==MioTypeKind::ARRAY)
			elemTy=convertType(node->type->base_type);
		if(!elemTy&&!node->array_lit.elements.empty()){
			auto* first=node->array_lit.elements[0];
			switch(first->kind){
				case AstNodeKind::INT_LIT:   elemTy=llvm::Type::getInt64Ty(ctx);break;
				case AstNodeKind::FLOAT_LIT: elemTy=llvm::Type::getDoubleTy(ctx);break;
				case AstNodeKind::BOOL_LIT:  elemTy=llvm::Type::getInt1Ty(ctx);break;
				case AstNodeKind::CHAR_LIT:  elemTy=llvm::Type::getInt8Ty(ctx);break;
				case AstNodeKind::STRING_LIT:elemTy=llvm::Type::getInt8Ty(ctx);break;
				default:                     elemTy=llvm::Type::getInt64Ty(ctx);break;
			}
		}
		if(!elemTy)elemTy=llvm::Type::getInt64Ty(ctx);
		auto* arrTy=llvm::ArrayType::get(elemTy,node->array_lit.elements.size());
		auto* alloca=createEntryAlloca(curFn,"arrlit",arrTy);
		for(size_t i=0;i<node->array_lit.elements.size();i++){
			llvm::Value* ev=genExpr(node->array_lit.elements[i]);
			if(!ev){
				error(node->line,node->col,"failed to generate array element "+std::to_string(i));
				return nullptr;
			}
			if(ev->getType()!=elemTy)ev=genCastValue(ev,elemTy,node->array_lit.elements[i]);
			llvm::Value* ptr=b.CreateGEP(arrTy,alloca,{llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),0),llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx),i)});
			b.CreateStore(ev,ptr);
		}
		return b.CreateLoad(arrTy,alloca);
	}
	llvm::Value* genCastExpr(AstNode* node){
		if(!node||!node->cast_expr.expr||!node->cast_expr.target_type){
			error(node?node->line:0,node?node->col:0,"null operand in cast expression");
			return nullptr;
		}
		llvm::Value* v=genExpr(node->cast_expr.expr);
		if(!v){
			error(node->line,node->col,"failed to generate expression in cast");
			return nullptr;
		}
		llvm::Type* target=convertType(node->cast_expr.target_type);
		return genCastValue(v,target,node->cast_expr.expr);
	}
	llvm::Value* genAssignExpr(AstNode* node){
		if(!node||!node->assign.left||!node->assign.right){
			error(node?node->line:0,node?node->col:0,"null operand in assignment expression");
			return nullptr;
		}
		if(!node->assign.resolved_op_method.empty()){
			llvm::Function* callee=funcDecls[node->assign.resolved_op_method];
			if(callee){
				std::vector<llvm::Value*> args;
				llvm::Value* thisPtr=genLValue(node->assign.left);
				if(!thisPtr)thisPtr=genExpr(node->assign.left);
				if(thisPtr){
					auto* calleeThisTy=callee->getFunctionType()->getParamType(0);
					if(auto* ai=llvm::dyn_cast<llvm::AllocaInst>(thisPtr)){
						if(ai->getAllocatedType()->isPointerTy())
							thisPtr=b.CreateLoad(ai->getAllocatedType(),thisPtr);
					}
					if(thisPtr->getType()!=calleeThisTy){
						thisPtr=b.CreateBitCast(thisPtr,calleeThisTy);
					}
				}
				args.push_back(thisPtr);
				llvm::Value* r=genExpr(node->assign.right);
				if(r){
					llvm::Type* paramTy=callee->getFunctionType()->getParamType(1);
					if(r->getType()!=paramTy)r=genCastValue(r,paramTy,node->assign.right);
					args.push_back(r);
				}
				return b.CreateCall(callee,args);
			}
		}
		
		llvm::Value* rhs=genExpr(node->assign.right);
		if(!rhs){
			error(node->line,node->col,"failed to generate right-hand side of assignment expression");
			return nullptr;
		}
		llvm::Value* ptr=genLValue(node->assign.left);
		if(!ptr){
			error(node->line,node->col,"failed to generate left-hand side of assignment expression");
			return nullptr;
		}
		llvm::Type* valTy=ptr->getType();
		if(valTy->isPointerTy()){
			llvm::Type* elemTy=resolveExprType(node->assign.left);
			if(rhs->getType()!=elemTy)rhs=genCastValue(rhs,elemTy,node->assign.right);
			if(node->assign.op!=TOK_ASSIGN){
				llvm::Value* lhs=b.CreateLoad(elemTy,ptr);
				switch(node->assign.op){
					case TOK_PLUS_ASSIGN:
						if(elemTy->isPointerTy()&&rhs->getType()->isIntegerTy()){
							MioType* lmio=resolveExprMioType(node->assign.left);
							llvm::Type* gepElemTy=llvm::Type::getInt8Ty(ctx);
							if(lmio&&lmio->kind==MioTypeKind::POINTER&&lmio->base_type&&lmio->base_type->kind!=MioTypeKind::VOID)
								gepElemTy=convertType(lmio->base_type);
							rhs=b.CreateGEP(gepElemTy,lhs,rhs);
						}else if(elemTy->isIntegerTy()||elemTy->isFloatingPointTy()){
							rhs=b.CreateAdd(lhs,rhs);
						}else{
							error(node->line,node->col,"internal error: unsupported operator+=");
							return nullptr;
						}
						break;
					case TOK_MINUS_ASSIGN:
						if(elemTy->isPointerTy()&&rhs->getType()->isIntegerTy()){
							MioType* lmio=resolveExprMioType(node->assign.left);
							llvm::Type* gepElemTy=llvm::Type::getInt8Ty(ctx);
							if(lmio&&lmio->kind==MioTypeKind::POINTER&&lmio->base_type&&lmio->base_type->kind!=MioTypeKind::VOID)
								gepElemTy=convertType(lmio->base_type);
							rhs=b.CreateGEP(gepElemTy,lhs,b.CreateNeg(rhs));
						}else if(elemTy->isIntegerTy()||elemTy->isFloatingPointTy()){
							rhs=b.CreateSub(lhs,rhs);
						}else{
							error(node->line,node->col,"internal error: unsupported operator-=");
							return nullptr;
						}
						break;
					case TOK_STAR_ASSIGN:
						if(elemTy->isIntegerTy()||elemTy->isFloatingPointTy())rhs=b.CreateMul(lhs,rhs);
						else{error(node->line,node->col,"internal error: unsupported operator*=");return nullptr;}
						break;
					case TOK_SLASH_ASSIGN:
						if(elemTy->isIntegerTy()||elemTy->isFloatingPointTy())rhs=elemTy->isFloatingPointTy()?b.CreateFDiv(lhs,rhs):b.CreateSDiv(lhs,rhs);
						else{error(node->line,node->col,"internal error: unsupported operator/=");return nullptr;}
						break;
					case TOK_PERCENT_ASSIGN:
						if(elemTy->isIntegerTy())rhs=b.CreateSRem(lhs,rhs);
						else{error(node->line,node->col,"internal error: unsupported operator%=");return nullptr;}
						break;
					case TOK_AND_ASSIGN:
						if(elemTy->isIntegerTy())rhs=b.CreateAnd(lhs,rhs);
						else{error(node->line,node->col,"internal error: unsupported operator&=");return nullptr;}
						break;
					case TOK_OR_ASSIGN:
						if(elemTy->isIntegerTy())rhs=b.CreateOr(lhs,rhs);
						else{error(node->line,node->col,"internal error: unsupported operator|=");return nullptr;}
						break;
					case TOK_XOR_ASSIGN:
						if(elemTy->isIntegerTy())rhs=b.CreateXor(lhs,rhs);
						else{error(node->line,node->col,"internal error: unsupported operator^=");return nullptr;}
						break;
					case TOK_LSHIFT_ASSIGN:
						if(elemTy->isIntegerTy())rhs=b.CreateShl(lhs,rhs);
						else{error(node->line,node->col,"internal error: unsupported operator<<=");return nullptr;}
						break;
					case TOK_RSHIFT_ASSIGN:
						if(elemTy->isIntegerTy())rhs=b.CreateAShr(lhs,rhs);
						else{error(node->line,node->col,"internal error: unsupported operator>>=");return nullptr;}
						break;
					default:
						error(node->line,node->col,"internal error: unsupported compound assignment operator");
						break;
				}
			}
		}
		b.CreateStore(rhs,ptr);
		return rhs;
	}
public:
	Compiler():b(ctx),curFn(nullptr),curBB(nullptr),thisAlloca(nullptr),optLevel(0),modName("mio"),filename(""),stringCounter(0),semantic(nullptr){
		mod=std::make_unique<llvm::Module>("mio",ctx);
		semantic=new SemanticAnalyzer();
	}
	void error(AstNode* node,const string& msg){
		fprintf(stderr,"%s:%d:%d: system error: %s\n",node->filename?node->filename->c_str():filename.c_str(),node->line,node->col,msg.c_str());
		g_error_count++;
	}
	void error(int line,int col,const string& msg){
		fprintf(stderr,"%s:%d:%d: system error: %s\n",filename.c_str(),line,col,msg.c_str());
		g_error_count++;
	}
	void error(const string& msg){
		fprintf(stderr,"error: %s\n",msg.c_str());
		g_error_count++;
	}
	~Compiler(){
		if(semantic) delete semantic;
	}
	void declareClassForward(AstNode* node){
		if(!node)return;
		switch(node->kind){
			case AstNodeKind::CLASS_DEF:{
				string mangled=mangleName(node->class_def.name);
				if(!classTypes.count(mangled)){
					classTypes[mangled]=llvm::StructType::create(ctx,mangled);
					forwardDeclaredClasses.insert(mangled);
				}
				string savedNs=currentNamespace;
				for(auto* nc:node->class_def.nested_classes){
					declareClassForward(nc);
				}
				currentNamespace=savedNs;
				break;
			}
			case AstNodeKind::BLOCK:
				for(auto* stmt:node->block.stmts){
					declareClassForward(stmt);
				}
				break;
			case AstNodeKind::NAMESPACE_DEF:{
				string savedNs=currentNamespace;
				if(!currentNamespace.empty())
					currentNamespace=currentNamespace+"::"+node->namespace_def.name;
				else
					currentNamespace=node->namespace_def.name;
				for(auto* decl:node->namespace_def.body){
					declareClassForward(decl);
				}
				currentNamespace=savedNs;
				break;
			}
			case AstNodeKind::IMPORT:
				break;
			default:break;
		}
	}
	void generate(AstNode* program){
		if(!program){
			error("null program");
			return;
		}
		semantic->analyze(program);
		if(semantic->hasErrors()) return;
		for(auto& [name,inst]:semantic->instantiatedClasses){
			string mangled=mangleName(name);
			if(!classTypes.count(mangled)){
				classTypes[mangled]=llvm::StructType::create(ctx,mangled);
			}
			forwardDeclaredClasses.insert(mangled);
		}
		for(auto* node:program->program.nodes){
			declareClassForward(node);
		}
		for(auto& [name,inst]:semantic->instantiatedClasses){
			string savedNs=currentNamespace;
			size_t dollarPos=name.find("$");
			size_t searchEnd=(dollarPos!=string::npos)?dollarPos:name.size();
			auto pos=name.rfind("::",searchEnd-1);
			if(pos!=string::npos){
				currentNamespace=name.substr(0,pos);
			}else{
				currentNamespace="";
			}
			declareClassMethods(inst);
			setupClassFields(inst);
			for(auto* nc:inst->class_def.nested_classes){
				declareClassMethods(nc);
				setupClassFields(nc);
			}
			currentNamespace=savedNs;
		}
		genProgram(program);
		if(g_error_count)return;
		for(auto& [name,inst]:semantic->instantiatedClasses){
			string savedNs=currentNamespace;
			size_t dollarPos=name.find("$");
			size_t searchEnd=(dollarPos!=string::npos)?dollarPos:name.size();
			auto pos=name.rfind("::",searchEnd-1);
			if(pos!=string::npos){
				currentNamespace=name.substr(0,pos);
			}else{
				currentNamespace="";
			}
			genClassMethods(inst);
			for(auto* nc:inst->class_def.nested_classes){
				genClassMethods(nc);
			}
			currentNamespace=savedNs;
		}
		if(g_error_count)return;
		emitGlobalCtors();
		if(llvm::verifyModule(*mod,&llvm::errs()))
			error("Error verifying module");
	}
	bool emitLLVM(const string& path){
		std::error_code ec;
		llvm::raw_fd_ostream os(path,ec,llvm::sys::fs::OF_None);
		if(ec){
			fprintf(stderr,"error: cannot open '%s': %s\n",path.c_str(),ec.message().c_str());
			return false;
		}
		mod->print(os,nullptr);
		return true;
	}
	void optimizeModule(){
		if(optLevel==0)return;
		llvm::LoopAnalysisManager LAM;
		llvm::FunctionAnalysisManager FAM;
		llvm::CGSCCAnalysisManager CGAM;
		llvm::ModuleAnalysisManager MAM;
		llvm::PassBuilder PB;
		PB.registerModuleAnalyses(MAM);
		PB.registerCGSCCAnalyses(CGAM);
		PB.registerFunctionAnalyses(FAM);
		PB.registerLoopAnalyses(LAM);
		PB.crossRegisterProxies(LAM,FAM,CGAM,MAM);
		llvm::OptimizationLevel level;
		switch(optLevel){
			case 1:level=llvm::OptimizationLevel::O1;break;
			case 2:level=llvm::OptimizationLevel::O2;break;
			case 3:level=llvm::OptimizationLevel::O3;break;
			default:level=llvm::OptimizationLevel::O2;break;
		}
		llvm::ModulePassManager MPM=PB.buildPerModuleDefaultPipeline(level);
		MPM.run(*mod,MAM);
	}
	bool emitToFile(const string& path,LLVMCodeGenFileType fileType,const char* kindName){
		LLVMInitializeAllTargetInfos();
		LLVMInitializeAllTargets();
		LLVMInitializeAllTargetMCs();
		LLVMInitializeAllAsmPrinters();
		LLVMInitializeAllAsmParsers();
		string targetTriple=llvm::sys::getProcessTriple();
		char* errMsg=nullptr;
		LLVMTargetRef targetRef=nullptr;
		if(LLVMGetTargetFromTriple(targetTriple.c_str(),&targetRef,&errMsg)){
			fprintf(stderr,"error: failed to get target for triple '%s': %s\n",targetTriple.c_str(),errMsg?errMsg:"unknown target error");
			if(errMsg)LLVMDisposeErrorMessage(errMsg);
			return false;
		}
		LLVMCodeGenOptLevel cgLevel=LLVMCodeGenLevelDefault;
		switch(optLevel){
			case 0: cgLevel=LLVMCodeGenLevelNone;break;
			case 1: cgLevel=LLVMCodeGenLevelLess;break;
			case 2: cgLevel=LLVMCodeGenLevelDefault;break;
			case 3: cgLevel=LLVMCodeGenLevelAggressive;break;
			default: cgLevel=LLVMCodeGenLevelDefault;break;
		}
		LLVMTargetMachineRef tm=LLVMCreateTargetMachine(
			targetRef,targetTriple.c_str(),"generic","",
			cgLevel,LLVMRelocPIC,LLVMCodeModelDefault);
		if(!tm){
			fprintf(stderr,"error: cannot create target machine for triple '%s'\n",targetTriple.c_str());
			return false;
		}
		auto* targetMachine=reinterpret_cast<llvm::TargetMachine*>(tm);
		mod->setDataLayout(targetMachine->createDataLayout());
		mod->setTargetTriple(llvm::Triple(targetTriple));
		if(LLVMTargetMachineEmitToFile(tm,reinterpret_cast<LLVMModuleRef>(mod.get()),const_cast<char*>(path.c_str()),fileType,&errMsg)){
			fprintf(stderr,"error: failed to emit %s file '%s': %s\n",kindName,path.c_str(),errMsg?errMsg:"unknown emit error");
			if(errMsg)LLVMDisposeErrorMessage(errMsg);
			LLVMDisposeTargetMachine(tm);
			return false;
		}
		LLVMDisposeTargetMachine(tm);
		return true;
	}
	bool emitObject(const string& path){
		return emitToFile(path,LLVMObjectFile,"object");
	}
	bool emitAssembly(const string& path){
		return emitToFile(path,LLVMAssemblyFile,"assembly");
	}
	bool linkExecutable(const string& objPath,const string& exePath,bool staticLink=false,const std::vector<string>& linkLibs={},const string& bundledLibPath=""){
		std::vector<string> files;
		files.push_back(objPath);
		return linkExecutableFiles(files,exePath,staticLink,linkLibs,bundledLibPath);
	}
	bool linkExecutableFiles(const std::vector<string>& objPaths,const string& exePath,bool staticLink=false,const std::vector<string>& linkLibs={},const string& bundledLibPath=""){
		string triple=llvm::sys::getProcessTriple();
		llvm::Triple t(triple);
		std::deque<string> strStorage;
		std::vector<const char*> args;
		auto addArg=[&](const string& s){
			strStorage.push_back(s);
			args.push_back(strStorage.back().c_str());
		};
		switch(t.getObjectFormat()){
			case llvm::Triple::COFF:{
				addArg("mioc");
				for(const auto& obj:objPaths){
					addArg(obj);
				}
				addArg("/out:"+exePath);
				addArg("/subsystem:console");
				addArg("/entry:mainCRTStartup");
				if(staticLink){
					addArg("/nodefaultlib:msvcrt");
					addArg("/nodefaultlib:libucrt");
					if(!bundledLibPath.empty()){
						addArg("/libpath:"+bundledLibPath);
					}
					addArg("/defaultlib:libcmt");
					addArg("/defaultlib:ucrt");
					addArg("/defaultlib:libvcruntime");
					addArg("/defaultlib:legacy_stdio_definitions");
				}else{
					if(!bundledLibPath.empty()){
						addArg("/libpath:"+bundledLibPath);
					}
					addArg("/defaultlib:msvcrt");
					addArg("/defaultlib:ucrt");
					addArg("/defaultlib:libvcruntime");
					addArg("/defaultlib:legacy_stdio_definitions");
					addArg("/nodefaultlib:libcmt");
				}
				for(const auto& lib:linkLibs){
					addArg(lib);
				}
				return lld::coff::link(args,llvm::outs(),llvm::errs(),false,false);
			}
			case llvm::Triple::ELF:{
				auto ccPath=llvm::sys::findProgramByName("cc");
				if(!ccPath){
					fprintf(stderr,"error: cannot find C compiler 'cc': %s\n",ccPath.getError().message().c_str());
					return false;
				}
				std::vector<string> argStorage;
				argStorage.reserve(1+objPaths.size()+3+linkLibs.size());
				argStorage.push_back("cc");
				for(const auto& obj:objPaths)argStorage.push_back(obj);
				argStorage.push_back("-o");
				argStorage.push_back(exePath);
				if(staticLink){
					argStorage.push_back("-static");
				}
				for(const auto& lib:linkLibs)argStorage.push_back(lib);
				std::vector<llvm::StringRef> args;
				args.reserve(argStorage.size());
				for(const auto& arg:argStorage)args.emplace_back(arg);
				string executionError;
				bool executionFailed=false;
				int ret=llvm::sys::ExecuteAndWait(*ccPath,args,std::nullopt,{},0,0,&executionError,&executionFailed);
				if(ret!=0){
					if(!executionError.empty())
						fprintf(stderr,"error: failed to execute C compiler: %s\n",executionError.c_str());
					else
						fprintf(stderr,"error: linking failed (cc exited with status %d)\n",ret);
					return false;
				}
				return true;
			}
			case llvm::Triple::MachO:{
				addArg("mioc");
				for(const auto& obj:objPaths){
					addArg(obj);
				}
				addArg("-o");
				addArg(exePath);
				addArg("-lSystem");
				for(const auto& lib:linkLibs){
					addArg(lib);
				}
				return lld::macho::link(args,llvm::outs(),llvm::errs(),false,false);
			}
			default:{
				fprintf(stderr,"error: unsupported target for linking\n");
				return false;
			}
		}
	}
	static string getExeExtension(){
#ifdef _WIN32
		return ".exe";
#else
		return "";
#endif
	}
	static void appendParamMangle(string& name,const std::vector<Param>& params){
		name+="(";
		for(size_t i=0;i<params.size();i++){
			if(i>0)name+=",";
			name+=mio_type_str(params[i].type);
		}
		name+=")";
	}
	static bool isObjectFile(const string& path){
		return path.size()>2&&path.substr(path.size()-2)==".o";
	}
	static bool isLLVMFile(const string& path){
		return path.size()>3&&path.substr(path.size()-3)==".ll";
	}
	static bool isAssemblyFile(const string& path){
		return path.size()>2&&path.substr(path.size()-2)==".s";
	}
	static void updateCacheField(llvm::SHA256& hash,const string& field){
		hash.update(std::to_string(field.size()));
		hash.update(":");
		hash.update(llvm::StringRef(field.data(),field.size()));
	}
	static string sha256Hex(const string& data){
		llvm::SHA256 hash;
		hash.update(llvm::StringRef(data.data(),data.size()));
		auto digest=hash.final();
		string result;
		result.reserve(digest.size()*2);
		for(uint8_t byte:digest){
			char encoded[3];
			snprintf(encoded,sizeof(encoded),"%02x",byte);
			result+=encoded;
		}
		return result;
	}
	static bool readBinaryFile(const string& path,string& content){
		std::ifstream file(path,std::ios::binary);
		if(!file.is_open())return false;
		std::ostringstream buffer;
		buffer<<file.rdbuf();
		if(file.bad())return false;
		content=buffer.str();
		return true;
	}
	static bool createCacheFingerprint(
		const string& input_file,
		const string& source,
		const Parser& parser,
		const std::unordered_map<string,int>& macros,
		const std::vector<string>& include_paths,
		const std::vector<string>& link_libs,
		bool emit_asm,
		bool compile_only,
		bool static_link,
		bool release,
		int opt_level,
		const std::unordered_map<string,string>& extern_modules,
		string& fingerprint,
		string& unreadable_dependency
	){
		llvm::SHA256 hash;
		auto add=[&](const string& field){updateCacheField(hash,field);};
		add("mioc-release-cache-v2");
		add(__DATE__ " " __TIME__);
		add(LLVM_VERSION_STRING);
		add(input_file);
		add(source);
		add(llvm::sys::getProcessTriple());
		add(std::to_string(emit_asm));
		add(std::to_string(compile_only));
		add(std::to_string(static_link));
		add(std::to_string(release));
		add(std::to_string(opt_level));
		add("include-paths");
		add(std::to_string(include_paths.size()));
		for(const auto& path:include_paths)add(path);
		std::vector<std::pair<string,int>> sortedMacros(macros.begin(),macros.end());
		std::sort(sortedMacros.begin(),sortedMacros.end(),[](const auto& a,const auto& b){return a.first<b.first;});
		add("macros");
		add(std::to_string(sortedMacros.size()));
		for(const auto& macro:sortedMacros){
			add(macro.first);
			add(std::to_string(macro.second));
		}
		std::vector<std::pair<string,string>> sortedModules(extern_modules.begin(),extern_modules.end());
		std::sort(sortedModules.begin(),sortedModules.end(),[](const auto& a,const auto& b){return a.first<b.first;});
		add("extern-modules");
		add(std::to_string(sortedModules.size()));
		for(const auto& module:sortedModules){
			add(module.first);
			add(module.second);
		}
		add("link-libraries");
		add(std::to_string(link_libs.size()));
		for(const auto& lib:link_libs)add(lib);
		add("dependencies");
		add(std::to_string(parser.imported_files.size()));
		for(const auto& dependency:parser.imported_files){
			auto content=parser.imported_file_contents.find(dependency);
			if(content==parser.imported_file_contents.end()){
				unreadable_dependency=dependency;
				return false;
			}
			add(dependency);
			add(content->second);
		}
		auto digest=hash.final();
		fingerprint.clear();
		fingerprint.reserve(digest.size()*2);
		for(uint8_t byte:digest){
			char encoded[3];
			snprintf(encoded,sizeof(encoded),"%02x",byte);
			fingerprint+=encoded;
		}
		return true;
	}
	static bool fileSHA256(const string& path,string& digest){
		string content;
		if(!readBinaryFile(path,content))return false;
		digest=sha256Hex(content);
		return true;
	}
	static void writeCacheMetadata(const string& cachePath,const string& fingerprint,const string& objectPath){
		string objectDigest;
		if(!fileSHA256(objectPath,objectDigest)){
			fprintf(stderr,"warning: unable to fingerprint cached object '%s'\n",objectPath.c_str());
			return;
		}
		std::ofstream metadata(cachePath,std::ios::binary|std::ios::trunc);
		if(!metadata||!(metadata<<fingerprint<<'\n'<<objectDigest<<'\n')){
			fprintf(stderr,"warning: unable to write release cache metadata '%s'\n",cachePath.c_str());
		}
	}
	bool compiling(
		const string& input_file,
		const string& output_file,
		const std::vector<string>& include_paths,
		std::unordered_map<string,int> &macros,
		const std::vector<string>& link_libs,
		const string& bundled_lib_path,
		bool emit_asm=false,
		bool compile_only=false,
		bool static_link=false,
		bool release=false,
		int opt_level=0,
		const std::unordered_map<string,string>& extern_modules=std::unordered_map<string,string>()
	){
		g_error_count=0;
		optLevel=opt_level;
		filename=input_file;
		size_t dot=input_file.find_last_of('.');
		modName=(dot!=string::npos)?input_file.substr(0,dot):input_file;
		mod=std::make_unique<llvm::Module>(modName,ctx);
		std::ifstream file(input_file,std::ios::binary);
		if(!file.is_open()){
			fprintf(stderr,"error: cannot open file '%s'\n",input_file.c_str());
			return false;
		}
		file.seekg(0,std::ios::end);
		std::streamsize size=file.tellg();
		file.seekg(0,std::ios::beg);
		if(size<=0){
			fprintf(stderr,"error: file '%s' is empty\n",input_file.c_str());
			return false;
		}
		string source(size,'\0');
		if(!file.read(&source[0],size)){
			fprintf(stderr,"error: failed to read file '%s'\n",input_file.c_str());
			return false;
		}
		file.close();
		Lexer lexer(source,input_file,macros);
		Parser parser(&lexer,input_file,include_paths,extern_modules);
		AstNode* program=parser.parse();
		lexer.releaseConsumedTokens();
		if(!program) return false;
		if(g_error_count){
			delete program;
			return false;
		}
		generate(program);
		if(g_error_count){
			delete program;
			return false;
		}
		string base_name=output_file.empty()?input_file:output_file;
		size_t dot2=base_name.find_last_of('.');
		if(dot2!=string::npos)base_name=base_name.substr(0,dot2);
		bool useCache=false;
		string cache_obj_path=base_name+".o";
		string cache_metadata_path=cache_obj_path+".mioc-cache";
		string cache_fingerprint;
		bool cacheFingerprintReady=false;
		bool cacheEligible=release&&!emit_asm&&!isLLVMFile(output_file)&&!isAssemblyFile(output_file)&&(!compile_only||isObjectFile(output_file));
		if(cacheEligible){
			string unreadableDependency;
			cacheFingerprintReady=createCacheFingerprint(input_file,source,parser,macros,include_paths,link_libs,emit_asm,compile_only,static_link,release,opt_level,extern_modules,cache_fingerprint,unreadableDependency);
			if(!cacheFingerprintReady){
				fprintf(stderr,"warning: release cache disabled; unable to read dependency '%s'\n",unreadableDependency.c_str());
			}else{
				std::ifstream metadata(cache_metadata_path,std::ios::binary);
				string storedFingerprint,storedObjectDigest,actualObjectDigest;
				if(metadata&&std::getline(metadata,storedFingerprint)&&std::getline(metadata,storedObjectDigest)&&storedFingerprint==cache_fingerprint&&fileSHA256(cache_obj_path,actualObjectDigest)&&storedObjectDigest==actualObjectDigest){
					useCache=true;
					fprintf(stdout,"[cache] using cached object file '%s'\n",cache_obj_path.c_str());
				}
			}
		}
		bool ok=true;
		if(useCache){
			string obj_path=base_name+".o";
			if(emit_asm||compile_only||isLLVMFile(output_file)||isAssemblyFile(output_file)||isObjectFile(output_file)){
				ok=true;
			}else{
				string exe_path=output_file.empty()?base_name+getExeExtension():output_file;
				ok=linkExecutable(obj_path,exe_path,static_link,link_libs,bundled_lib_path);
				if(ok)fprintf(stdout,"Generated: %s\n",exe_path.c_str());
				else fprintf(stderr,"error: linking failed\n");
			}
		}else if(isLLVMFile(output_file)){
			string ll_path=output_file.empty()?base_name+".ll":output_file;
			ok=emitLLVM(ll_path);
			if(ok)fprintf(stdout,"Generated: %s\n",ll_path.c_str());
		}else if(emit_asm||isAssemblyFile(output_file)){
			string asm_path=output_file.empty()?base_name+".s":output_file;
			optimizeModule();
			ok=emitAssembly(asm_path);
			if(ok)fprintf(stdout,"Generated: %s\n",asm_path.c_str());
		}else if(compile_only||isObjectFile(output_file)){
			string obj_path=output_file.empty()?base_name+".o":output_file;
			optimizeModule();
			ok=emitObject(obj_path);
			if(ok&&cacheEligible&&cacheFingerprintReady&&obj_path==cache_obj_path)
				writeCacheMetadata(cache_metadata_path,cache_fingerprint,obj_path);
			if(ok)fprintf(stdout,"Generated: %s\n",obj_path.c_str());
		}else{
			string obj_path=base_name+".o";
			optimizeModule();
			ok=emitObject(obj_path);
			if(!ok){
				fprintf(stderr,"error: failed to emit object file '%s'\n",obj_path.c_str());
				delete program;
				return false;
			}
			if(cacheEligible&&cacheFingerprintReady)
				writeCacheMetadata(cache_metadata_path,cache_fingerprint,obj_path);
			string exe_path=output_file.empty()?base_name+getExeExtension():output_file;
			ok=linkExecutable(obj_path,exe_path,static_link,link_libs,bundled_lib_path);
			if(ok){
				fprintf(stdout,"Generated: %s\n",exe_path.c_str());
				if(!release)std::remove(obj_path.c_str());
			}else{
				fprintf(stderr,"error: linking failed for '%s'\n",exe_path.c_str());
			}
		}
		delete program;
		return ok;
	}
};
#endif