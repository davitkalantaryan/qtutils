//
// repo:            qtutils
// file:            networkaccessmanagerv02.hpp
// path:			include/qtutils/networkaccessmanagerv02qu.hpp
// created on:		2026 Sep 05
// created by:		Davit Kalantaryan (davit.kalantaryan@desy.de)
//

#pragma once

#include <qtutils/export_symbols.h>
#include <cinternal/disable_compiler_warnings.h>
#include <functional>
#include <qtutils/disable_utils_warnings.h>
#include <QByteArray>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QNetworkAccessManager>
#ifdef QTUTILS_HTTP_SERVER_TOOLS
#include <QHttpServerRequest>
#endif
#include <cinternal/undisable_compiler_warnings.h>


class QTUTILS_EXPORT QuCoreNetReplyArgV02;


namespace qtutils { namespace core{ namespace network{


class QTUTILS_EXPORT Reply;
class CPPUTILS_DLL_PRIVATE Reply_p;
class CPPUTILS_DLL_PRIVATE AccessManager_p;
class CPPUTILS_DLL_PRIVATE QuCoreNetReplyArgV02_p;
typedef ::std::function<QNetworkReply*(QNetworkAccessManager*)>    TypeRestCall;


class QTUTILS_EXPORT AccessManager final
{
public:
    ~AccessManager();
    AccessManager();

    Reply* AnyRestCall(const TypeRestCall& a_restCallFnc);
    Reply* AnyRestCall(bool a_isSingleton,const TypeRestCall& a_restCallFnc);
    Reply* AnyRestCall(int a_timeoutMs, const TypeRestCall& a_restCallFnc);
    Reply* AnyRestCall(int a_timeoutMs, bool a_isSingleton, const TypeRestCall& a_restCallFnc);
    void RestartNetAccessManager();
    void StopAndCleanNetAccessManager();
    QNetworkAccessManager* pQtNetAccessMngr()const noexcept;
    int exitTimeoutMs()const noexcept;
    void SetExitTimeoutMs(int a_exitTimeoutMs)noexcept;

private:
    AccessManager_p* const  m_data_p;

private:
    AccessManager(const AccessManager&)=delete;
    AccessManager(AccessManager&&)=delete;
    AccessManager& operator=(const AccessManager&)=delete;
    AccessManager& operator=(AccessManager&&)=delete;
};


class QTUTILS_EXPORT Reply final : public QObject
{
    Q_OBJECT
public:
    void Abort();
    QNetworkReply* qtNetworkReply()const noexcept;
    int timeoutMs()const noexcept;
    bool isTimedOut()const noexcept;
    bool isSingleton()const noexcept;
    bool isPending()const noexcept;
    void MakeThisCallBlockExit()noexcept;

private:
signals:
    void finished(QuCoreNetReplyArgV02);

public:
    ~Reply() override;  // don't panic it is deleted automatically :)
private:
    Reply(AccessManager_p* CPPUTILS_ARG_NN a_pAccsMngr, int a_timeoutMs, bool a_isSingleton, const TypeRestCall& a_restCallFnc);

private:
    Reply_p* const      m_data_p;

private:
    Reply(const Reply&) = delete;
    Reply(Reply&&) = delete;
    Reply& operator=(const Reply&) = delete;
    Reply& operator=(Reply&&) = delete;
    friend class AccessManager;
    friend class QuCoreNetReplyArgV02_p;
};


QTUTILS_EXPORT void PrepareHeadersRaw(const QByteArray& a_contTypeHeader,QNetworkRequest* a_pRequet, const QString& a_agent);
QTUTILS_EXPORT void PrepareJsonHeaders(QNetworkRequest* a_pRequet, const QString& a_agent);
QTUTILS_EXPORT void PrepareJsonHeadersWithAuth(QNetworkRequest* a_pRequet, const QString& a_authToken, const QString& a_agent);
QTUTILS_EXPORT void PrepareMPartHeaders(QNetworkRequest* a_pRequet, const QString& a_agent);
QTUTILS_EXPORT void PrepareMPartHeadersWithAuth(QNetworkRequest* a_pRequet, const QString& a_authToken,const QString& a_agent);
QTUTILS_EXPORT void ErrorByteArray(const QNetworkReply::NetworkError&,const ::qtutils::core::network::Reply& a_replyHandlerIn, QByteArray* CPPUTILS_IN_OUT a_pData);
QTUTILS_EXPORT QString CorectUrl(const QString& a_url);
QTUTILS_EXPORT QString NetworkErrorCodeString(const QNetworkReply::NetworkError& a_errorCode);
#ifdef QTUTILS_HTTP_SERVER_TOOLS
QTUTILS_EXPORT QByteArray HttpRequestMethodToByteArray(const QHttpServerRequest::Method& a_method);
#endif


}}}  //  namespace qtutils { namespace core{ namespace network{

class QTUTILS_EXPORT QuCoreNetReplyArgV02 final
{
public:
    ~QuCoreNetReplyArgV02() noexcept;
    QuCoreNetReplyArgV02(::qtutils::core::network::Reply* CPPUTILS_ARG_NN a_pReply);
    QuCoreNetReplyArgV02(const QuCoreNetReplyArgV02& a_cM) noexcept;
    QuCoreNetReplyArgV02(QuCoreNetReplyArgV02&& a_mM) noexcept;
    QuCoreNetReplyArgV02& operator=(const QuCoreNetReplyArgV02& a_cM) noexcept;
    QuCoreNetReplyArgV02& operator=(QuCoreNetReplyArgV02&& a_mM) noexcept;
    ::qtutils::core::network::Reply* get()const noexcept;
private:
    ::qtutils::core::network::QuCoreNetReplyArgV02_p*   m_data_p;
    friend class ::qtutils::core::network::Reply_p;
};
Q_DECLARE_METATYPE(QuCoreNetReplyArgV02)
