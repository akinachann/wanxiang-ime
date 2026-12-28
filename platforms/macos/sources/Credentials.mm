// SPDX-License-Identifier: GPL-3.0-only
#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include <CommonCrypto/CommonDigest.h>
#include "credentials.h"
#include <stdexcept>

namespace wanxiang {
std::string credential(const std::string &account, const std::string *password) {
    @autoreleasepool {
        NSMutableDictionary *query = [@{
            (__bridge id)kSecClass : (__bridge id)kSecClassGenericPassword,
            (__bridge id)kSecAttrService : @"org.wanxiang.inputmethod.WebDAV",
            (__bridge id)kSecAttrAccount : [NSString stringWithUTF8String:account.c_str()]
        } mutableCopy];
        if (password) {
            NSData *data = [NSData dataWithBytes:password->data() length:password->size()];
            NSDictionary *attributes = @{(__bridge id)kSecValueData : data};
            OSStatus status =
                SecItemUpdate((__bridge CFDictionaryRef)query, (__bridge CFDictionaryRef)attributes);
            if (status == errSecItemNotFound) {
                [query addEntriesFromDictionary:attributes];
                status = SecItemAdd((__bridge CFDictionaryRef)query, nullptr);
            }
            if (status == errSecSuccess)
                return *password;
        } else {
            query[(__bridge id)kSecReturnData] = @YES;
            CFTypeRef result = nullptr;
            if (SecItemCopyMatching((__bridge CFDictionaryRef)query, &result) == errSecSuccess) {
                NSData *data = CFBridgingRelease(result);
                return std::string(static_cast<const char *>(data.bytes), data.length);
            }
        }
        throw std::runtime_error("无法访问钥匙串，请解锁或重新填写密码");
    }
}
std::string digest(const std::string &content) {
    unsigned char hash[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(content.data(), static_cast<CC_LONG>(content.size()), hash);
    std::string result;
    const char hex[] = "0123456789abcdef";
    for (auto byte : hash) {
        result += hex[byte >> 4];
        result += hex[byte & 15];
    }
    return result;
}
} // namespace wanxiang
