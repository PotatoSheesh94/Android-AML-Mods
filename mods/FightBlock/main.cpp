#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <jni.h>
#include <mod/amlmod.h>
#include <mod/logger.h>
#include "fight_block_overlay_dex.h"

#if !defined(IAML_VER) || IAML_VER < 01050000
#error "FightBlock requires AML 1.5.0 development headers."
#endif

MYMOD(net.potatosheesh.fightblock, FightBlock, 0.2.0, PotatoSheesh)
NEEDGAME(com.rockstargames.gtasa)
BEGIN_DEPLIST()
    ADD_DEPENDENCY_VER(net.rusjj.aml, 1.4.0)
END_DEPLIST()

namespace {
constexpr const char* kPackage="com.rockstargames.gtasa";
constexpr const char* kVersion="2.11.311";
constexpr const char* kOverlayClass="net.potatosheesh.fightblock.FightBlockOverlay";
using GetBlockFn=uint32_t(*)(void*);
GetBlockFn gOriginalGetBlock=nullptr;
std::atomic<bool> gBlockHeld{false};
jobject gOverlay=nullptr;
jobject gActivity=nullptr;

bool HasException(JNIEnv* e){if(!e->ExceptionCheck())return false;e->ExceptionClear();return true;}

bool GetVersion(char* out,size_t cap){
 if(!out||cap<2||!aml)return false;
 out[0]='\0';
 JNIEnv* e=aml->GetJNIEnvironment(); jobject ctx=aml->GetAppContextObject();
 if(!e||!ctx)return false;
 jclass cc=e->GetObjectClass(ctx); if(!cc||HasException(e))return false;
 jmethodID gpm=e->GetMethodID(cc,"getPackageManager","()Landroid/content/pm/PackageManager;");
 if(!gpm||HasException(e)){e->DeleteLocalRef(cc);return false;}
 jobject pm=e->CallObjectMethod(ctx,gpm); if(!pm||HasException(e)){e->DeleteLocalRef(cc);return false;}
 jclass pc=e->GetObjectClass(pm);
 jmethodID gpi=e->GetMethodID(pc,"getPackageInfo","(Ljava/lang/String;I)Landroid/content/pm/PackageInfo;");
 if(!gpi||HasException(e)){e->DeleteLocalRef(pc);e->DeleteLocalRef(pm);e->DeleteLocalRef(cc);return false;}
 jstring pn=e->NewStringUTF(kPackage);
 jobject pi=e->CallObjectMethod(pm,gpi,pn,0);
 if(HasException(e)||!pi){e->DeleteLocalRef(pn);e->DeleteLocalRef(pc);e->DeleteLocalRef(pm);e->DeleteLocalRef(cc);return false;}
 jclass pic=e->GetObjectClass(pi);
 jfieldID vf=e->GetFieldID(pic,"versionName","Ljava/lang/String;");
 jstring vs=vf?static_cast<jstring>(e->GetObjectField(pi,vf)):nullptr;
 const char* chars=vs?e->GetStringUTFChars(vs,nullptr):nullptr;
 bool ok=chars!=nullptr;
 if(ok){std::snprintf(out,cap,"%s",chars);e->ReleaseStringUTFChars(vs,chars);}
 if(vs)e->DeleteLocalRef(vs);e->DeleteLocalRef(pic);e->DeleteLocalRef(pi);e->DeleteLocalRef(pn);
 e->DeleteLocalRef(pc);e->DeleteLocalRef(pm);e->DeleteLocalRef(cc);
 return ok&&!HasException(e);
}

uint32_t GetBlockHook(void* pad){
 if(gBlockHeld.load(std::memory_order_acquire))return 1;
 return gOriginalGetBlock?gOriginalGetBlock(pad):0;
}

bool InstallBlockHook(){
 uintptr_t lib=aml->GetLib("libGame.so");
 if(!lib){logger->Error("GTA SA 2.11.311 libGame.so was not found.");return false;}
 void* target=reinterpret_cast<void*>(aml->GetSym(lib,"_ZN4CPad8GetBlockEv"));
 if(!target){logger->Error("CPad::GetBlock export was not found. Blocking remains disabled.");return false;}
 if(!aml->Hook(target,reinterpret_cast<void*>(&GetBlockHook),reinterpret_cast<void**>(&gOriginalGetBlock))||!gOriginalGetBlock){
  logger->Error("Could not install the CPad::GetBlock hook.");return false;
 }
 logger->Info("Resolved and hooked exported CPad::GetBlock symbol.");
 return true;
}

void JNICALL OnBlockChanged(JNIEnv*,jclass,jboolean down){gBlockHeld.store(down==JNI_TRUE,std::memory_order_release);}

void AttachOverlay(void*){
 JNIEnv* e=aml->GetJNIEnvironment();
 if(!e||!gOverlay||!gActivity)return;
 jclass c=e->GetObjectClass(gOverlay);
 jmethodID m=c?e->GetMethodID(c,"attach","(Landroid/app/Activity;)V"):nullptr;
 if(m)e->CallVoidMethod(gOverlay,m,gActivity);
 if(HasException(e))logger->Error("FightBlock overlay attachment failed.");
 else if(m)logger->Info("Hold-to-block button attached.");
 if(c)e->DeleteLocalRef(c);
}
}

ON_MOD_LOAD(){
 logger->SetTag("FightBlock");
 const char* pkg=aml->GetRealCurrentGame();
 if(!pkg||std::strcmp(pkg,kPackage)!=0){logger->Error("Unsupported GTA SA package.");return;}
 char version[64]={};
 if(!GetVersion(version,sizeof(version))||std::strcmp(version,kVersion)!=0){
  logger->Error("FightBlock requires GTA SA 2.11.311. Detected: %s",version[0]?version:"unknown");return;
 }
 if(!InstallBlockHook())return;
 JNIEnv* e=aml->GetJNIEnvironment();if(!e)return;
 jobject local=aml->InjectSmaliDEX(FightBlockOverlay_dex,FightBlockOverlay_dex_len,kOverlayClass);
 if(!local){logger->Error("Could not inject FightBlock overlay DEX.");return;}
 jclass c=e->GetObjectClass(local);if(!c)return;
 JNINativeMethod methods[]={{const_cast<char*>("onBlockButtonChanged"),const_cast<char*>("(Z)V"),reinterpret_cast<void*>(OnBlockChanged)}};
 if(e->RegisterNatives(c,methods,1)!=JNI_OK){if(e->ExceptionCheck())e->ExceptionClear();logger->Error("Could not register block button callback.");e->DeleteLocalRef(c);return;}
 jobject activity=aml->GetCurrentActivity();if(!activity){e->DeleteLocalRef(c);logger->Error("Current game Activity unavailable.");return;}
 gOverlay=e->NewGlobalRef(local);gActivity=e->NewGlobalRef(activity);e->DeleteLocalRef(c);
 if(!gOverlay||!gActivity){logger->Error("Could not retain overlay references.");return;}
 if(!aml->PushToJavaUIThread(AttachOverlay,nullptr)){logger->Error("Could not schedule block button UI.");return;}
 logger->Info("FightBlock initialized for GTA SA Classic 2.11.311.");
}

ON_MOD_UNLOAD(){
 gBlockHeld.store(false,std::memory_order_release);
 JNIEnv* e=aml?aml->GetJNIEnvironment():nullptr;
 if(e&&gOverlay&&gActivity){
  jclass c=e->GetObjectClass(gOverlay);
  jmethodID m=c?e->GetMethodID(c,"detach","(Landroid/app/Activity;)V"):nullptr;
  if(m)e->CallVoidMethod(gOverlay,m,gActivity);
  if(HasException(e)){}
  if(c)e->DeleteLocalRef(c);
  e->DeleteGlobalRef(gOverlay);e->DeleteGlobalRef(gActivity);
 }
 gOverlay=nullptr;gActivity=nullptr;
}
