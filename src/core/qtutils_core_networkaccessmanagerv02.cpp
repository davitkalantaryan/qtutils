//
// repo:            qtutils
// file:            qtutils_core_networkaccessmanagerv02.cpp
// path:			src/core/qtutils_core_networkaccessmanagerv02.cpp
// created on:		2026 Sep 05
// created by:		Davit Kalantaryan (davit.kalantaryan@desy.de)
//


#include <qtutils/core/networkaccessmanagerv02qu.hpp>
#include <qtutils/core/utils.hpp>
#include <cinternal/bistateflags.h>
#include <cinternal/disable_compiler_warnings.h>
#include <stdexcept>
#include <atomic>
#include <vector>
#include <utility>
#include <qtutils/disable_utils_warnings.h>
#include <QMetaObject>
#include <QTimer>
#include <QEvent>
#include <QEventLoop>
#include <QCoreApplication>
#include <QPointer>
#include <QThread>
#include <cinternal/undisable_compiler_warnings.h>


namespace qtutils { namespace core{ namespace network{


class CPPUTILS_DLL_PRIVATE QuCoreNetReplyArgV02_p
{
public:
    bool Reset() noexcept;
private:
    QPointer<::qtutils::core::network::Reply> m_pReply;
    ::std::atomic<int>                  m_count;
    friend class ::QuCoreNetReplyArgV02;
    friend class Reply_p;
};


class CPPUTILS_DLL_PRIVATE RaiiDeleter
{
public:
    typedef ::std::function<void(void)> TypeDeleter;
public:
    ~RaiiDeleter();
    RaiiDeleter(const TypeDeleter& a_dltr);
private:
    const TypeDeleter   m_dltr;
private:
    RaiiDeleter(const RaiiDeleter&)=delete;
    RaiiDeleter(RaiiDeleter&&)=delete;
    RaiiDeleter& operator=(const RaiiDeleter&)=delete;
    RaiiDeleter& operator=(RaiiDeleter&&)=delete;
};


class CPPUTILS_DLL_PRIVATE NetStopEvent final : public QEvent
{
public:
    NetStopEvent();
private:
    NetStopEvent(const NetStopEvent&)=delete;
    NetStopEvent(NetStopEvent&&)=delete;
    NetStopEvent& operator=(const NetStopEvent&)=delete;
    NetStopEvent& operator=(NetStopEvent&&)=delete;
};


class CPPUTILS_DLL_PRIVATE NetWaitEventLoop final : public QEventLoop
{
public:
    NetWaitEventLoop(AccessManager_p* CPPUTILS_ARG_NN a_netAccMngr_p);

private:
    bool event(QEvent* a_event) override;

private:
    AccessManager_p* const      m_netAccMngr_p;
};


class CPPUTILS_DLL_PRIVATE Reply_p
{
public:
    Reply* const                    m_pParent;
    QuCoreNetReplyArgV02            m_finishArg;
    AccessManager_p* const          m_pParentAccessMngr;
    QNetworkReply*                  m_pQtNetReply;
    const int                       m_timeoutMs;
    TypeRestCall                    m_restCallFnc;
    QMetaObject::Connection         m_connFinished;
    QMetaObject::Connection         m_connTimeout;
    QTimer                          m_timeoutTimer;
    Reply_p                         *m_prev, *m_next;
    CPPUTILS_BISTATE_FLAGS_UN(
        hasTimeout,
        abortOrFinishCalled,
        finishEmitted,
        blockExit,
        isSingleton,
        hasRealFinish,
        cleanDone,
        started,
        active,
        starting,
        completing,
        abortRequested
    )m_flagsBS;

public:
    ~Reply_p();
    Reply_p(Reply* CPPUTILS_ARG_NN a_pParent,AccessManager_p* CPPUTILS_ARG_NN a_pAccsMngr, int a_timeoutMs, bool a_isSingleton, const TypeRestCall& a_restCallFnc);

    inline void StartInline(bool a_deferred);
    inline void CompleteInline(bool a_abort, bool a_timeout, bool a_realFinish);
    inline void ReleaseActiveInline() noexcept;

    inline void DisconnectAllConnectionsInline();
    inline void EmitFinishedInline();
    inline void AbortInline();
    inline void ResetInline() noexcept;
    inline void CleanDataInline() noexcept;

private:
    Reply_p(const Reply_p&)=delete;
    Reply_p(Reply_p&&)=delete;
    Reply_p& operator=(const Reply_p&)=delete;
    Reply_p& operator=(Reply_p&&)=delete;
};


class CPPUTILS_DLL_PRIVATE AccessManager_p final
{
public:
    QNetworkAccessManager*  m_pQtNetAccessManager;
    NetWaitEventLoop        m_finalLoop;
    QTimer                  m_tmrEL;
    Reply_p*                m_pFirst;
    Reply_p*                m_pLast;
    int                     m_exitTimeoutMs;
    int                     m_callbackDepth = 0;
    int                     m_activeCalls = 0;
    CPPUTILS_BISTATE_FLAGS_UN(
        quitOngoing,
        singletonActive,
        dispatchPosted,
        dispatchRunning
    )m_flagsBS;

public:
    AccessManager_p();

    inline void CheckOwnerThreadInline()const;
    inline Reply_p* NextPendingInline()const noexcept;
    inline void SchedulePendingInline();
    inline void DispatchPendingInline();
    inline void AbortPendingRepliesInline(bool a_includeBlockExit);
    inline void DestroyQtNetAccessManagerInline();

private:
    AccessManager_p(const AccessManager_p&)=delete;
    AccessManager_p(AccessManager_p&&)=delete;
    AccessManager_p& operator=(const AccessManager_p&)=delete;
    AccessManager_p& operator=(AccessManager_p&&)=delete;
};


/*///////////////////////////////////////////////////////////////////////////////////////////////////////////////*/

// A request cancelled before it starts has no actual QNetworkReply.
// Give existing finished handlers a valid reply with a meaningful error.
class CPPUTILS_DLL_PRIVATE PendingErrorReply final : public QNetworkReply
{
public:
    PendingErrorReply(QNetworkReply::NetworkError a_error, const QString& a_text)
    {
        open(QIODevice::ReadOnly);
        setError(a_error,a_text);
        setFinished(true);
    }
    void abort() override {}
protected:
    qint64 readData(char*,qint64) override { return -1; }
};


static inline void DisconnectMetaConnectionInline(QMetaObject::Connection* CPPUTILS_ARG_NN a_pMetaConn){
    if(*a_pMetaConn){
        QObject::disconnect(*a_pMetaConn);
        *a_pMetaConn = QMetaObject::Connection();
    }  //  if(*a_pMetaConn){
}


inline void Reply_p::DisconnectAllConnectionsInline(){
    DisconnectMetaConnectionInline(&m_connTimeout);
    DisconnectMetaConnectionInline(&m_connFinished);
    m_timeoutTimer.stop();
}


inline void Reply_p::EmitFinishedInline(){
    if(m_flagsBS.rd.finishEmitted_false){
        AccessManager_p* const pAccessMngr = m_pParentAccessMngr;
        const RaiiDeleter aCallbackDone([pAccessMngr](){
            --pAccessMngr->m_callbackDepth;
        });
        ++pAccessMngr->m_callbackDepth;
        m_flagsBS.wr.finishEmitted = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
        emit m_pParent->finished(m_finishArg);
    }
}


inline void Reply_p::AbortInline(){
    if((m_flagsBS.rd.abortOrFinishCalled_false)&&m_pQtNetReply){
        m_flagsBS.wr.abortOrFinishCalled = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
        m_pQtNetReply->abort();
    }
}


inline void Reply_p::ReleaseActiveInline() noexcept
{
    if(m_flagsBS.rd.active_true){
        m_flagsBS.wr.active = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
        --m_pParentAccessMngr->m_activeCalls;
        if(m_flagsBS.rd.isSingleton_true){
            m_pParentAccessMngr->m_flagsBS.wr.singletonActive = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
        }
    }
}


inline void Reply_p::CompleteInline(bool a_abort, bool a_timeout, bool a_realFinish)
{
    if(m_flagsBS.rd.cleanDone_true || m_flagsBS.rd.finishEmitted_true || m_flagsBS.rd.completing_true){
        return;
    }
    if(m_flagsBS.rd.starting_true){
        // A factory can reenter the event loop before returning its reply.
        if(a_abort){ m_flagsBS.wr.abortRequested = CPPUTILS_BISTATE_MAKE_BITS_TRUE; }
        return;
    }

    m_flagsBS.wr.completing = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
    AccessManager_p* const pAccessMngr = m_pParentAccessMngr;
    ++pAccessMngr->m_callbackDepth;
    const RaiiDeleter aDone([pAccessMngr](){
        --pAccessMngr->m_callbackDepth;
        pAccessMngr->SchedulePendingInline();
    });
    m_flagsBS.wr.blockExit = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
    if(a_timeout){ m_flagsBS.wr.hasTimeout = CPPUTILS_BISTATE_MAKE_BITS_TRUE; }
    if(a_realFinish){ m_flagsBS.wr.hasRealFinish = CPPUTILS_BISTATE_MAKE_BITS_TRUE; }
    DisconnectAllConnectionsInline();
    m_restCallFnc = TypeRestCall();

    if(!m_pQtNetReply){
        m_pQtNetReply = new PendingErrorReply(QNetworkReply::OperationCanceledError,
                                             QStringLiteral("Request cancelled before start"));
    }
    // Keep the exclusive slot occupied through abort() and finished callbacks.
    const QPointer<Reply> pGuard(m_pParent);
    if(a_abort){ AbortInline(); }
    if(!pGuard || m_flagsBS.rd.cleanDone_true){ return; }
    m_flagsBS.wr.abortOrFinishCalled = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
    const RaiiDeleter aRelease([this,pGuard](){
        if(pGuard && m_flagsBS.rd.cleanDone_false){
            ReleaseActiveInline();
            ResetInline();
        }
    });
    EmitFinishedInline();
}


inline void Reply_p::ResetInline() noexcept
{
    QuCoreNetReplyArgV02_p* const pShrdPtr = m_finishArg.m_data_p;
    // Release the internal reference exactly once, even during shutdown.
    m_finishArg.m_data_p = nullptr;
    if(pShrdPtr && pShrdPtr->Reset()){
        delete pShrdPtr;
    }
}


inline void Reply_p::CleanDataInline() noexcept
{
    if(m_flagsBS.rd.cleanDone_true){
        return;
    }
    m_flagsBS.wr.cleanDone = CPPUTILS_BISTATE_MAKE_BITS_TRUE;

    DisconnectAllConnectionsInline();
    QuCoreNetReplyArgV02_p* const pShrdMem = m_finishArg.m_data_p;
    m_finishArg.m_data_p = nullptr;
    if(pShrdMem){
        // Defensive cleanup if Reply is destroyed before normal completion.
        pShrdMem->m_pReply.clear();
        if(pShrdMem->Reset()){
            delete pShrdMem;
        }
    }
    if(m_prev){
        m_prev->m_next = this->m_next;
    }
    else{
        // if tehre is no previous, then this one is teh first
        m_pParentAccessMngr->m_pFirst = m_next;
    }
    if(m_next){
        m_next->m_prev = this->m_prev;
    }
    else{
        // this is last one
        m_pParentAccessMngr->m_pLast = this->m_prev;
    }
    // Explicit deletion of an active wrapper must not let a singleton overlap
    // a request that is still in flight. Normal completion releases this earlier.
    if(m_flagsBS.rd.active_true && m_pQtNetReply && !m_pQtNetReply->isFinished()){
        m_pQtNetReply->abort();
    }
    ReleaseActiveInline();
    m_restCallFnc = TypeRestCall();
    // QNetworkReply may still be emitting finished(). Do not delete it directly.
    QNetworkReply* const pQtNetReply = m_pQtNetReply;
    m_pQtNetReply = nullptr;
    if(pQtNetReply){
        pQtNetReply->deleteLater();
    }
    if(m_pParentAccessMngr->m_flagsBS.rd.quitOngoing_true){
        NetStopEvent* const pStpEvnt = new NetStopEvent();
        QCoreApplication::postEvent(&(m_pParentAccessMngr->m_finalLoop),pStpEvnt);
    }
    else{
        m_pParentAccessMngr->SchedulePendingInline();
    }
}


inline void AccessManager_p::CheckOwnerThreadInline()const
{
    if(QThread::currentThread()!=m_finalLoop.thread()){
        throw ::std::runtime_error("AccessManager called from a non-owning thread");
    }
}


inline Reply_p* AccessManager_p::NextPendingInline()const noexcept
{
    if(m_flagsBS.rd.quitOngoing_true || !m_pQtNetAccessManager || m_flagsBS.rd.singletonActive_true){
        return nullptr;
    }
    Reply_p* pNormal = nullptr;
    for(Reply_p* pReply=m_pFirst; pReply; pReply=pReply->m_next){
        if(pReply->m_flagsBS.rd.started_true || pReply->m_flagsBS.rd.completing_true ||
           pReply->m_flagsBS.rd.finishEmitted_true || pReply->m_flagsBS.rd.cleanDone_true){
            continue;
        }
        if(pReply->m_flagsBS.rd.isSingleton_true){
            // A waiting singleton is a barrier: let existing normal calls drain.
            return m_activeCalls ? nullptr : pReply;
        }
        if(!pNormal){ pNormal = pReply; }
    }
    return pNormal;
}


inline void AccessManager_p::SchedulePendingInline()
{
    if(m_flagsBS.rd.dispatchPosted_true || m_flagsBS.rd.dispatchRunning_true || m_callbackDepth || !NextPendingInline()){
        return;
    }
    m_flagsBS.wr.dispatchPosted = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
    if(!QMetaObject::invokeMethod(&m_finalLoop,[this](){
        m_flagsBS.wr.dispatchPosted = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
        DispatchPendingInline();
    },Qt::QueuedConnection)){
        m_flagsBS.wr.dispatchPosted = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
    }
}


inline void AccessManager_p::DispatchPendingInline()
{
    if(m_flagsBS.rd.dispatchRunning_true || m_callbackDepth){ return; }
    m_flagsBS.wr.dispatchRunning = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
    const RaiiDeleter aDone([this](){
        m_flagsBS.wr.dispatchRunning = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
        SchedulePendingInline();
    });
    // Re-evaluate the priority after every call: a factory can enqueue another.
    while(Reply_p* const pReply = NextPendingInline()){
        pReply->StartInline(true);
    }
}


inline void AccessManager_p::AbortPendingRepliesInline(bool a_includeBlockExit)
{
    struct ReplyEntry{
        QPointer<Reply> pParent;
        Reply_p* pReply;
    };
    ::std::vector<ReplyEntry> replies;
    for(Reply_p* pReply=m_pFirst; pReply; pReply=pReply->m_next){
        replies.push_back({QPointer<Reply>(pReply->m_pParent),pReply});
    }
    for(const ReplyEntry& entry : replies){
        Reply_p* const pReply = entry.pReply;
        if(!entry.pParent || pReply->m_flagsBS.rd.cleanDone_true ||
           pReply->m_flagsBS.rd.finishEmitted_true ||
           (!a_includeBlockExit && pReply->m_flagsBS.rd.active_true && pReply->m_flagsBS.rd.blockExit_true)){
            continue;
        }
        // Do not start buffered requests during shutdown. Cancel them even if
        // marked blockExit; that flag protects only already-started requests.
        pReply->CompleteInline(true,false,false);
    }
}


inline void AccessManager_p::DestroyQtNetAccessManagerInline()
{
    CheckOwnerThreadInline();
    if(m_flagsBS.rd.quitOngoing_true){
        return;
    }

    if(m_callbackDepth){
        throw ::std::runtime_error("Network shutdown must be deferred until the current callback returns");
    }

    QMetaObject::Connection connExitTimeout;
    const RaiiDeleter aCleanup([this,&connExitTimeout](){
        m_tmrEL.stop();
        DisconnectMetaConnectionInline(&connExitTimeout);
        m_flagsBS.wr.quitOngoing = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
    });
    m_flagsBS.wr.quitOngoing = CPPUTILS_BISTATE_MAKE_BITS_TRUE;

    if(m_pFirst){
        AbortPendingRepliesInline(false);
        if(m_pFirst && (m_exitTimeoutMs>=0)){
            connExitTimeout = QObject::connect(&m_tmrEL, &QTimer::timeout, &m_finalLoop,[this](){
                m_tmrEL.stop();
                AbortPendingRepliesInline(true);
            });
            m_tmrEL.setSingleShot(true);
            m_tmrEL.start(m_exitTimeoutMs);
        }
        // Do not enter a nested event loop if all replies are already cleaned.
        if(m_pFirst){
            m_finalLoop.exec();
        }
        // The thread's event loop may have been stopped externally.
        // Never discard a nonempty reply list or delete its network manager.
        if(m_pFirst){
            throw ::std::runtime_error("Network cleanup interrupted with pending replies");
        }
    }  //  if(m_pFirst){

    m_pLast = m_pFirst = nullptr;
    QNetworkAccessManager* const pQtNetAccessManager = m_pQtNetAccessManager;
    m_pQtNetAccessManager = nullptr;
    delete pQtNetAccessManager;
}

/*///////////////////////////////////////////////////////////////////////////////////////////////////////////////*/

AccessManager::~AccessManager()
{
    delete m_data_p;
}


AccessManager::AccessManager()
:
    m_data_p(new AccessManager_p())
{
}


Reply* AccessManager::AnyRestCall(int a_timeoutMs, bool a_isSingleton, const TypeRestCall& a_restCallFnc)
{
    m_data_p->CheckOwnerThreadInline();
    if(m_data_p->m_flagsBS.rd.quitOngoing_true){
        throw ::std::runtime_error("Network manager shutdown is ongoing");
    }
    if(!m_data_p->m_pQtNetAccessManager){
        throw ::std::runtime_error("Network manager is not available");
    }
    if(!a_restCallFnc){
        throw ::std::invalid_argument("Empty REST call factory");
    }
    Reply* const pRetReply = new Reply(m_data_p,a_timeoutMs,a_isSingleton,a_restCallFnc);
    // Preserve immediate creation when no exclusive barrier exists.
    if(m_data_p->NextPendingInline()==pRetReply->m_data_p){
        try{
            pRetReply->m_data_p->StartInline(false);
        }
        catch(...){
            delete pRetReply;
            throw;
        }
    }
    else{
        m_data_p->SchedulePendingInline();
    }
    return pRetReply;
}


Reply* AccessManager::AnyRestCall(int a_timeoutMs, const TypeRestCall& a_restCallFnc)
{
    return AnyRestCall(a_timeoutMs,false,a_restCallFnc);
}


Reply* AccessManager::AnyRestCall(const TypeRestCall& a_restCallFnc)
{
    return AnyRestCall(-1,a_restCallFnc);
}


Reply* AccessManager::AnyRestCall(bool a_isSingleton,const TypeRestCall& a_restCallFnc)
{
    return AnyRestCall(-1,a_isSingleton,a_restCallFnc);
}


void AccessManager::RestartNetAccessManager()
{
    m_data_p->CheckOwnerThreadInline();
    // Do not create a second manager from a reentrant shutdown callback.
    if(m_data_p->m_flagsBS.rd.quitOngoing_true){
        return;
    }
    m_data_p->DestroyQtNetAccessManagerInline();
    m_data_p->m_pQtNetAccessManager = new QNetworkAccessManager();
}


void AccessManager::StopAndCleanNetAccessManager()
{
    m_data_p->DestroyQtNetAccessManagerInline();
}


QNetworkAccessManager* AccessManager::pQtNetAccessMngr()const noexcept
{
    return m_data_p->m_pQtNetAccessManager;
}


int AccessManager::exitTimeoutMs()const noexcept
{
    return m_data_p->m_exitTimeoutMs;
}


void AccessManager::SetExitTimeoutMs(int a_exitTimeoutMs)noexcept
{
    m_data_p->m_exitTimeoutMs = a_exitTimeoutMs;
}


/*///////////////////////////////////////////////////////////////////////////////////////////////////////////////*/

Reply::~Reply()
{
    delete m_data_p;
}


Reply::Reply(AccessManager_p* CPPUTILS_ARG_NN a_pAccsMngr, int a_timeoutMs, bool a_isSingleton, const TypeRestCall& a_restCallFnc)
:
    m_data_p(new Reply_p(this,a_pAccsMngr,a_timeoutMs,a_isSingleton,a_restCallFnc))
{
}


void Reply::Abort()
{
    m_data_p->m_pParentAccessMngr->CheckOwnerThreadInline();
    m_data_p->CompleteInline(true,false,false);
}


QNetworkReply* Reply::qtNetworkReply()const noexcept
{
    return m_data_p->m_pQtNetReply;
}


int Reply::timeoutMs()const noexcept
{
    return m_data_p->m_timeoutMs;
}


bool Reply::isTimedOut()const noexcept
{
    return static_cast<bool>(m_data_p->m_flagsBS.rd.hasTimeout_true);
}


bool Reply::isSingleton()const noexcept
{
    return static_cast<bool>(m_data_p->m_flagsBS.rd.isSingleton_true);
}


bool Reply::isPending()const noexcept
{
    return m_data_p->m_flagsBS.rd.started_false && m_data_p->m_flagsBS.rd.completing_false &&
           m_data_p->m_flagsBS.rd.finishEmitted_false && m_data_p->m_flagsBS.rd.cleanDone_false;
}


void Reply::MakeThisCallBlockExit()noexcept
{
    m_data_p->m_flagsBS.wr.blockExit = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
}


/*///////////////////////////////////////////////////////////////////////////////////////////////////////////////*/

AccessManager_p::AccessManager_p()
:
    m_pQtNetAccessManager(nullptr),
    m_finalLoop(this),
    m_pFirst(nullptr),
    m_pLast(nullptr),
    m_exitTimeoutMs(-1)
{
    m_flagsBS.wr_all = CPPUTILS_BISTATE_MAKE_ALL_BITS_FALSE;
    qRegisterMetaType< QuCoreNetReplyArgV02 >( "QuCoreNetReplyArgV02" );
    m_pQtNetAccessManager = new QNetworkAccessManager();
}


/*///////////////////////////////////////////////////////////////////////////////////////////////////////////////*/

Reply_p::~Reply_p()
{
    CleanDataInline();
}


Reply_p::Reply_p(Reply* CPPUTILS_ARG_NN a_pParent,AccessManager_p* CPPUTILS_ARG_NN a_pAccsMngr, int a_timeoutMs, bool a_isSingleton, const TypeRestCall& a_restCallFnc)
    :
    m_pParent(a_pParent),
    m_finishArg(a_pParent),
    m_pParentAccessMngr(a_pAccsMngr),
    m_pQtNetReply(nullptr),
    m_timeoutMs(a_timeoutMs),
    m_restCallFnc(a_restCallFnc)
{
    m_flagsBS.wr_all = CPPUTILS_BISTATE_MAKE_ALL_BITS_FALSE;
    if(a_isSingleton){ m_flagsBS.wr.isSingleton = CPPUTILS_BISTATE_MAKE_BITS_TRUE; }
    m_next = nullptr;
    if(m_pParentAccessMngr->m_pLast){
        m_pParentAccessMngr->m_pLast->m_next = this;
    }
    else {
        m_pParentAccessMngr->m_pFirst = this;
    }
    m_prev = m_pParentAccessMngr->m_pLast;
    m_pParentAccessMngr->m_pLast = this;
}


inline void Reply_p::StartInline(bool a_deferred)
{
    AccessManager_p* const pAccessMngr = m_pParentAccessMngr;
    m_flagsBS.wr.started = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
    m_flagsBS.wr.active = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
    m_flagsBS.wr.starting = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
    ++pAccessMngr->m_activeCalls;
    if(m_flagsBS.rd.isSingleton_true){ pAccessMngr->m_flagsBS.wr.singletonActive = CPPUTILS_BISTATE_MAKE_BITS_TRUE; }
    ++pAccessMngr->m_callbackDepth;
    const RaiiDeleter aDone([pAccessMngr](){
        --pAccessMngr->m_callbackDepth;
        pAccessMngr->SchedulePendingInline();
    });
    TypeRestCall restCallFnc = ::std::move(m_restCallFnc);
    try{
        m_pQtNetReply = restCallFnc(pAccessMngr->m_pQtNetAccessManager);
        if(!m_pQtNetReply){
            throw ::std::runtime_error("Unable to create Qt QNetworkReply");
        }
    }
    catch(const ::std::exception& a_error){
        m_flagsBS.wr.starting = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
        if(!a_deferred){ throw; }
        m_pQtNetReply = new PendingErrorReply(QNetworkReply::UnknownNetworkError,
                                             QString::fromUtf8(a_error.what()));
        CompleteInline(false,false,false);
        return;
    }
    catch(...){
        m_flagsBS.wr.starting = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
        if(!a_deferred){ throw; }
        m_pQtNetReply = new PendingErrorReply(QNetworkReply::UnknownNetworkError,
                                             QStringLiteral("REST call factory failed"));
        CompleteInline(false,false,false);
        return;
    }
    m_flagsBS.wr.starting = CPPUTILS_BISTATE_MAKE_BITS_FALSE;

    m_connFinished = QObject::connect(m_pQtNetReply,&QNetworkReply::finished,m_pParent,[this](){
        CompleteInline(false,false,true);
    });

    if(m_timeoutMs>=0 && m_flagsBS.rd.abortRequested_false && !m_pQtNetReply->isFinished()){
        m_timeoutTimer.setSingleShot(true);
        m_connTimeout = QObject::connect(&m_timeoutTimer,&QTimer::timeout,m_pParent,[this](){
            CompleteInline(true,true,false);
        });
        m_timeoutTimer.start(m_timeoutMs);
    }

    // Never emit finished synchronously before AnyRestCall returns its handle.
    if(m_flagsBS.rd.abortRequested_true || m_pQtNetReply->isFinished()){
        QMetaObject::invokeMethod(m_pParent,[this](){
            if(m_flagsBS.rd.abortRequested_true){ CompleteInline(true,false,false); }
            else{ CompleteInline(false,false,true); }
        },Qt::QueuedConnection);
    }
}


/*///////////////////////////////////////////////////////////////////////////////////////////////////////////////*/

RaiiDeleter::~RaiiDeleter()
{
    m_dltr();
}


RaiiDeleter::RaiiDeleter(const TypeDeleter& a_dltr)
:
    m_dltr(a_dltr)
{
}


/*////////////////////////////////////////////////////////////////////////////////////////////////////////////////////*/

static inline QEvent::Type GenerateAndGetEventType02Inline(){
    static const QEvent::Type evType = static_cast<QEvent::Type>(QEvent::registerEventType());
    return evType;
}


NetStopEvent::NetStopEvent()
    :
    QEvent(GenerateAndGetEventType02Inline())
{
}


/*////////////////////////////////////////////////////////////////////////////////////////////////////////////////////*/

NetWaitEventLoop::NetWaitEventLoop(AccessManager_p* CPPUTILS_ARG_NN a_netAccMngr_p)
    :
    m_netAccMngr_p(a_netAccMngr_p)
{
}


bool NetWaitEventLoop::event(QEvent* a_event)
{
    if(a_event->type()==GenerateAndGetEventType02Inline()){
        if(!(m_netAccMngr_p->m_pFirst)){
            if(m_netAccMngr_p->m_tmrEL.isActive()){
                m_netAccMngr_p->m_tmrEL.stop();
            }
            if(this->isRunning()){
                this->quit();
            }
        }  //  if(!(m_netAccMngr_p->m_pFirst)){
        return true;
    }  //  f(a_event->type()==GenerateAndGetEventTypeInline()){
    return QEventLoop::event(a_event);
}


/*////////////////////////////////////////////////////////////////////////////////////////////////////////////////////*/

QTUTILS_EXPORT void PrepareHeadersRaw(const QByteArray& a_contTypeHeader, QNetworkRequest* a_pRequet, const QString& a_agent)
{
    a_pRequet->setHeader(QNetworkRequest::ContentTypeHeader, a_contTypeHeader);
    a_pRequet->setRawHeader("Client-Device", QSysInfo::machineHostName().toUtf8() );

#ifdef CPPUTILS_EMSCRIPTEN_IS_USED
    static_cast<void>(a_agent);  // each browser has its own agent
#else
    a_pRequet->setHeader(QNetworkRequest::UserAgentHeader, a_agent);  // each browser has its own agent

    {
        // todo: comment below 3 lines
        QSslConfiguration conf = a_pRequet->sslConfiguration();
        conf.setPeerVerifyMode(QSslSocket::VerifyNone);
        a_pRequet->setSslConfiguration(conf);
    }

#endif
}


QTUTILS_EXPORT void PrepareJsonHeaders(QNetworkRequest* a_pRequet, const QString& a_agent)
{
    PrepareHeadersRaw("application/json",a_pRequet,a_agent);
}


QTUTILS_EXPORT void PrepareJsonHeadersWithAuth(QNetworkRequest* a_pRequet, const QString& a_authToken,const QString& a_agent)
{
    ::std::string authString = ::std::string("Bearer ") + a_authToken.toStdString();
    a_pRequet->setRawHeader("Authorization",authString.c_str());
    PrepareJsonHeaders(a_pRequet, a_agent);
}


QTUTILS_EXPORT void PrepareMPartHeadersWithAuth(QNetworkRequest* a_pRequet, const QString& a_authToken,const QString& a_agent)
{
    ::std::string authString = ::std::string("Bearer ") + a_authToken.toStdString();
    a_pRequet->setRawHeader("Authorization",authString.c_str());
    PrepareMPartHeaders(a_pRequet,a_agent);
}


QTUTILS_EXPORT void PrepareMPartHeaders(QNetworkRequest* a_pRequet, const QString& a_agent)
{
    a_pRequet->setRawHeader("Client-Device", QSysInfo::machineHostName().toUtf8() );

#ifdef CPPUTILS_EMSCRIPTEN_IS_USED
    static_cast<void>(a_agent);  // each browser has its own agent
#else
    a_pRequet->setHeader(QNetworkRequest::UserAgentHeader, a_agent);  // each browser has its own agent

    {
        // todo: comment below 3 lines
        QSslConfiguration conf = a_pRequet->sslConfiguration();
        conf.setPeerVerifyMode(QSslSocket::VerifyNone);
        a_pRequet->setSslConfiguration(conf);
    }

#endif

    a_pRequet->setRawHeader("Accept", "*/*");
}


QTUTILS_EXPORT void ErrorByteArray(const QNetworkReply::NetworkError&,const Reply& a_replyHandlerIn, QByteArray* CPPUTILS_IN_OUT a_pData)
{
    QByteArray& responseByteArray = *a_pData;
    if(responseByteArray.isEmpty()){
        if(a_replyHandlerIn.isTimedOut()){
            responseByteArray = "timeout";
        }
        else{
            responseByteArray = a_replyHandlerIn.qtNetworkReply()->errorString().toLocal8Bit();
            if(responseByteArray.isEmpty()){
                responseByteArray = "unknown";
            }
        }
    } // if(responseByteArray.isEmpty()){
}


QTUTILS_EXPORT QString CorectUrl(const QString& a_url)
{
    if((a_url.size()>0)&&(a_url.back()==QChar('/'))){
        QString retStr(a_url);
        retStr.chop(1);
        return retStr;
    }

    return a_url;
}


QTUTILS_EXPORT QString NetworkErrorCodeString(const QNetworkReply::NetworkError& a_errorCode)
{
    QString errStr = utils::QtEnumToString(a_errorCode);
    errStr.push_back('(');
    errStr += QString::number(static_cast<int>(a_errorCode));
    errStr.push_back(')');
    return errStr;
}


#ifdef QTUTILS_HTTP_SERVER_TOOLS
QTUTILS_EXPORT QByteArray HttpRequestMethodToByteArray(const QHttpServerRequest::Method& a_method)
{
    const QMetaEnum metaEnum = QMetaEnum::fromType<QHttpServerRequest::Method>();
    const char* cpcVerb =  metaEnum.valueToKey(static_cast<int>(a_method));
    if(!cpcVerb){
        return "";
    }
    const char* cpcLastDblPoints = strrchr(cpcVerb,':');
    if(cpcLastDblPoints){
        return QByteArray(cpcLastDblPoints+1).toUpper();
    }
    return QByteArray(cpcVerb).toUpper();
}
#endif


bool QuCoreNetReplyArgV02_p::Reset() noexcept
{
    if((--m_count)!=0){
        return false;
    }
    ::qtutils::core::network::Reply* const pReply = m_pReply.data();
    m_pReply.clear();
    if(pReply){
        if(QThread::currentThread()==pReply->thread()){
            pReply->m_data_p->CleanDataInline();
            pReply->deleteLater();
        }
        else{
            // A queued signal argument may release its last reference in
            // another thread. Only clean Qt objects in their owning thread.
            QMetaObject::invokeMethod(pReply,[pReply](){
                pReply->m_data_p->CleanDataInline();
                pReply->deleteLater();
            },Qt::QueuedConnection);
        }
    }
    // The last reference owns destruction of this control block.
    return true;
}


}}}  //  namespace qtutils { namespace core{ namespace network{


QuCoreNetReplyArgV02::~QuCoreNetReplyArgV02() noexcept
{
    if(m_data_p){
        if(m_data_p->Reset()){
            ::qtutils::core::network::QuCoreNetReplyArgV02_p* const data_p = m_data_p;
            m_data_p = nullptr;
            delete data_p;
        }
    }  //  if(m_data_p){
}


QuCoreNetReplyArgV02::QuCoreNetReplyArgV02(::qtutils::core::network::Reply* CPPUTILS_ARG_NN a_pReply)
    :
    m_data_p(nullptr)
{
    m_data_p = new ::qtutils::core::network::QuCoreNetReplyArgV02_p();
    m_data_p->m_count = 1;
    m_data_p->m_pReply = a_pReply;
}


QuCoreNetReplyArgV02::QuCoreNetReplyArgV02(const QuCoreNetReplyArgV02& a_cM) noexcept
    :
    m_data_p(a_cM.m_data_p)
{
    if(m_data_p){
        ++(m_data_p->m_count);
    }
}


QuCoreNetReplyArgV02::QuCoreNetReplyArgV02(QuCoreNetReplyArgV02&& a_mM) noexcept
    :
    m_data_p(a_mM.m_data_p)
{
    a_mM.m_data_p = nullptr;
}


QuCoreNetReplyArgV02& QuCoreNetReplyArgV02::operator=(const QuCoreNetReplyArgV02& a_cM) noexcept
{
    if(m_data_p!=(a_cM.m_data_p)){
        if(m_data_p){
            if(m_data_p->Reset()){
                ::qtutils::core::network::QuCoreNetReplyArgV02_p* const data_p = m_data_p;
                m_data_p = nullptr;
                delete data_p;
            }  //  if(m_data_p->Reset()){
        }  //  if(m_data_p){

        m_data_p = a_cM.m_data_p;
        if(m_data_p){
            ++(m_data_p->m_count);
        }
    }  //  if(m_data_p!=(a_cM.m_data_p)){

    return *this;
}


QuCoreNetReplyArgV02& QuCoreNetReplyArgV02::operator=(QuCoreNetReplyArgV02&& a_mM) noexcept
{
    ::qtutils::core::network::QuCoreNetReplyArgV02_p* const pThis = m_data_p;
    m_data_p = a_mM.m_data_p;
    a_mM.m_data_p = pThis;
    return *this;
}


::qtutils::core::network::Reply* QuCoreNetReplyArgV02::get()const noexcept
{
    if(m_data_p){
        return m_data_p->m_pReply.data();
    }
    return nullptr;
}
