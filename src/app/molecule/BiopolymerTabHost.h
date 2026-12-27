// src/app/molecule/BiopolymerTabHost.h
#ifndef BIOPOLYMERTABHOST_H
#define BIOPOLYMERTABHOST_H

#include <atomic>
#include <memory>

class DocumentState;

// Tab-management abstraction used by tab-level OpenAsNew imports (M1) and
// Recover Chemistry Only into a new tab (M2) so molecule_model and multi-tab
// UI hosts share identical transactional createFreshTab / dropFreshTab rollback.
class BiopolymerTabHost {
public:
    virtual ~BiopolymerTabHost() {
        m_alive->store(false, std::memory_order_release);
    }
    std::weak_ptr<const std::atomic<bool>> lifetimeToken() const { return m_alive; }
    virtual int activeTabId() const = 0;
    virtual DocumentState* documentStateForTab(int tabId) = 0;
    virtual int createFreshTab() = 0;        // creates & activates a new blank tab, returns tabId
    virtual void dropFreshTab(int tabId) = 0; // closes failed fresh tab & restores previous active tab
    virtual void activateTab(int tabId) = 0;

private:
    std::shared_ptr<std::atomic<bool>> m_alive = std::make_shared<std::atomic<bool>>(true);
};

#endif // BIOPOLYMERTABHOST_H
