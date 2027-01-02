// SHA-256 with CNG's functions (windows.h in this folder).

#pragma once

#include "windows.h"

struct Sha256State;
using BCRYPT_ALG_HANDLE = int*;
using BCRYPT_HASH_HANDLE = Sha256State*;
#define BCRYPT_SHA256_ALGORITHM L"SHA256"
int BCryptOpenAlgorithmProvider(BCRYPT_ALG_HANDLE* algorithm, const wchar_t* name, const wchar_t*, ULONG);
int BCryptCreateHash(BCRYPT_ALG_HANDLE algorithm, BCRYPT_HASH_HANDLE* hash, void*, ULONG, void*, ULONG, ULONG);
int BCryptHashData(BCRYPT_HASH_HANDLE hash, PUCHAR data, ULONG size, ULONG);
int BCryptFinishHash(BCRYPT_HASH_HANDLE hash, PUCHAR digest, ULONG size, ULONG);
int BCryptDestroyHash(BCRYPT_HASH_HANDLE hash);
int BCryptCloseAlgorithmProvider(BCRYPT_ALG_HANDLE algorithm, ULONG);
