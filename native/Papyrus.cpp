#include "PCH.h"
#include "Papyrus.h"

namespace MFO::Papyrus {

    namespace {

        std::atomic<std::uint32_t> g_dispatches{ 0 };
        std::atomic<std::uint32_t> g_failures{ 0 };

        RE::BSScript::Internal::VirtualMachine* VM() {
            return RE::BSScript::Internal::VirtualMachine::GetSingleton();
        }

        // A form's VM handle. The policy is what maps a TESForm to the identity
        // the VM knows it by; there is no shortcut that skips it.
        // Returns false when no VM identity exists. INVALID IS NOT ZERO --
        // GetHandleForObject returns the policy's own sentinel on failure, and
        // that sentinel is nonzero in Skyrim. Comparing against 0 lets a failed
        // handle through to dispatch and makes the failure counters lie about
        // where it died. po3's PapyrusExtender checks EmptyHandle(); so do we.
        bool HandleFor(RE::TESForm* a_form, RE::VMHandle& a_out) {
            auto* vm = VM();
            if (!vm || !a_form) return false;
            auto* policy = vm->GetObjectHandlePolicy();
            if (!policy) return false;
            const auto h = policy->GetHandleForObject(
                static_cast<RE::VMTypeID>(a_form->GetFormType()), a_form);
            if (h == policy->EmptyHandle()) return false;
            a_out = h;
            return true;
        }

        // Packs a_src as an object of the script class a_class, the class the FUNCTION SIGNATURE names. The VM does not widen a
        // packed argument: RemoveItem(Form, ...) refuses a WEAPON and logs "received incompatible arguments" in Papyrus.0.log
        // while DispatchMethodCall2 still returns true (field 2026-12-22, D4). MakeFunctionArguments packs by the C++ pointer's
        // own FORMTYPE, i.e. the concrete class, so the class is named here instead. PackHandle (fork src/RE/P/PackUnpack.cpp)
        // then finds or creates a bound object of that class and stamps the variable with that class's type; the handle policy
        // accepts any plain form handle as "Form" (AE 1.6.1170 HandleIsType, id 53505, typeID 0).
        bool PackAs(RE::BSScript::Variable& a_out, RE::TESForm* a_src, const char* a_class) {
            auto* vm = VM();
            RE::VMTypeID id = 0;
            if (!vm || !a_src || !vm->GetTypeIDForScriptObject(a_class, id)) return false;
            RE::BSScript::PackHandle(&a_out, a_src, id);
            return !a_out.IsNoneObject();
        }

        // ObjectReference.RemoveItem(Form akItemToRemove, int aiCount, bool abSilent, ObjectReference akOtherContainer), the two
        // object arguments already packed (PackAs). A default `container` is None.
        struct RemoveItemArgs final : public RE::BSScript::IFunctionArguments {
            RE::BSScript::Variable item;
            RE::BSScript::Variable container;
            std::int32_t           count = 0;
            bool operator()(RE::BSScrapArray<RE::BSScript::Variable>& a_dst) const override {
                a_dst.resize(4);
                a_dst[0] = item;
                a_dst[1].SetSInt(count);
                a_dst[2].SetBool(true);   // abSilent
                a_dst[3] = container;
                return true;
            }
        };

    }

    bool Available() {
        auto* vm = VM();
        return vm && vm->GetObjectHandlePolicy() != nullptr;
    }

    bool DoCombatSpellApply(RE::Actor* a_caster, RE::SpellItem* a_spell,
                            RE::TESObjectREFR* a_target) {
        if (!a_caster || !a_spell || !a_target) {
            ++g_failures;
            return false;
        }

        auto* vm = VM();
        if (!vm) { ++g_failures; return false; }

        RE::VMHandle handle{};
        if (!HandleFor(a_caster, handle)) {
            // No VM identity for this actor. The caller must fall back rather
            // than silently do nothing.
            ++g_failures;
            return false;
        }

        // MakeFunctionArguments RETURNS A RAW `new` -- the VM packs the
        // arguments synchronously during dispatch and never takes ownership, so
        // a bare local leaks one allocation per call. At tick cadence that is a
        // slow leak, which is the worst kind to find later.
        std::unique_ptr<RE::BSScript::IFunctionArguments> args{
            RE::MakeFunctionArguments(std::move(a_spell), std::move(a_target)) };
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;

        // DispatchMethodCall2 is the HANDLE form -- the object form would need a
        // bound script instance, and Actor.psc's natives are reachable by class
        // name against the handle without one.
        const bool ok = vm->DispatchMethodCall2(handle, "Actor", "DoCombatSpellApply",
                                                args.get(), callback);
        if (ok) ++g_dispatches;
        else    ++g_failures;
        return ok;
    }

    bool DispatchActivate(RE::TESObjectREFR* a_ref, RE::TESObjectREFR* a_activator) {
        if (!a_ref || !a_activator) {
            ++g_failures;
            return false;
        }

        auto* vm = VM();
        if (!vm) { ++g_failures; return false; }

        // The handle is the REF's (the thing being activated); the follower
        // rides along as akActionRef. Same policy mapping as DoCombatSpellApply.
        RE::VMHandle handle{};
        if (!HandleFor(a_ref, handle)) {
            ++g_failures;
            return false;
        }

        // abDefaultProcessingOnly=false: run the FULL activation (an ammo/gold
        // pile's default processing IS the pickup; false also lets any
        // OnActivate blocks fire exactly as a real activation would).
        // unique_ptr for the same MakeFunctionArguments leak noted above.
        std::unique_ptr<RE::BSScript::IFunctionArguments> args{
            RE::MakeFunctionArguments(std::move(a_activator), false) };
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;

        // Handle form again: ObjectReference.psc's Activate is native and
        // reachable by class name against the handle, no bound script needed.
        const bool ok = vm->DispatchMethodCall2(handle, "ObjectReference", "Activate",
                                                args.get(), callback);
        if (ok) ++g_dispatches;
        else    ++g_failures;
        return ok;
    }

    bool DispatchMoveTo(RE::TESObjectREFR* a_ref, RE::TESObjectREFR* a_target, float a_dx, float a_dy, float a_dz) {
        if (!a_ref || !a_target) { ++g_failures; return false; }
        auto* vm = VM();
        if (!vm) { ++g_failures; return false; }

        // The handle is the MOVED ref's; the target rides along as akTarget.
        RE::VMHandle handle{};
        if (!HandleFor(a_ref, handle)) { ++g_failures; return false; }

        // unique_ptr for the same MakeFunctionArguments leak noted above.
        std::unique_ptr<RE::BSScript::IFunctionArguments> args{
            RE::MakeFunctionArguments(std::move(a_target), std::move(a_dx), std::move(a_dy), std::move(a_dz), false) };
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;

        const bool ok = vm->DispatchMethodCall2(handle, "ObjectReference", "MoveTo", args.get(), callback);
        if (ok) ++g_dispatches;
        else    ++g_failures;
        return ok;
    }

    bool DispatchWornHealth(RE::Actor* a_actor, std::int32_t a_hand, std::int32_t a_slotMask, float a_value) {
        if (!a_actor) { ++g_failures; return false; }
        auto* vm = VM();
        if (!vm) { ++g_failures; return false; }

        // A STATIC call: WornObject is an SKSE global-function class, so there is no handle and no bound script.
        // unique_ptr for the same MakeFunctionArguments leak noted above.
        std::unique_ptr<RE::BSScript::IFunctionArguments> args{
            RE::MakeFunctionArguments(std::move(a_actor), std::move(a_hand), std::move(a_slotMask), std::move(a_value)) };
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;

        const bool ok = vm->DispatchStaticCall("WornObject", "SetItemHealthPercent", args.get(), callback);
        if (ok) ++g_dispatches;
        else    ++g_failures;
        return ok;
    }

    bool DispatchRemoveItem(RE::TESObjectREFR* a_ref, RE::TESForm* a_item, std::int32_t a_count) {
        if (!a_ref || !a_item || a_count <= 0) { ++g_failures; return false; }
        auto* vm = VM();
        if (!vm) { ++g_failures; return false; }

        RE::VMHandle handle{};
        if (!HandleFor(a_ref, handle)) { ++g_failures; return false; }

        // Smithing materials (ingots, ore, leather, strips) are MISC. Anything else is refused, not guessed.
        if (!a_item->As<RE::TESObjectMISC>()) { ++g_failures; return false; }
        // akOtherContainer = None: the item is destroyed, not moved.
        RemoveItemArgs args;
        args.count = a_count;
        if (!PackAs(args.item, a_item, "Form")) { ++g_failures; return false; }
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;

        const bool ok = vm->DispatchMethodCall2(handle, "ObjectReference", "RemoveItem", &args, callback);
        if (ok) ++g_dispatches;
        else    ++g_failures;
        return ok;
    }

    bool DispatchMoveItem(RE::TESObjectREFR* a_from, RE::TESForm* a_item, std::int32_t a_count, RE::TESObjectREFR* a_to) {
        if (!a_from || !a_item || !a_to || a_count <= 0 || a_from == a_to) { ++g_failures; return false; }
        auto* vm = VM();
        if (!vm) { ++g_failures; return false; }

        // THE RECEIVER MUST HAVE A BOUND SCRIPT OBJECT (review F1, 86e3t212u). DispatchMethodCall2 resolves the receiver through its
        // bound script object, and a ref with no script attached has none: the call returns false (Linux-Native-Tools actor-ai-
        // and-packages.md section 3, field-proven on a scriptless alias). The MFO storage chest has no script. CommonLib's own
        // argument packing binds a fresh native-class object for exactly this case (PackHandle, fork src/RE/P/PackUnpack.cpp:
        // FindBoundObject, else CreateObject + BindID), so the receiver is run through the same road first; the destination is
        // bound by that same road when the arguments are packed below. An actor receiver (a follower) normally has one already.
        {
            RE::BSScript::Variable bound;
            RE::BSScript::PackHandle(&bound, a_from, static_cast<RE::VMTypeID>(a_from->GetFormType()));
            if (bound.IsNoneObject()) { ++g_failures; return false; }
        }

        RE::VMHandle handle{};
        if (!HandleFor(a_from, handle)) { ++g_failures; return false; }

        if (!a_item->As<RE::TESObjectWEAP>() && !a_item->As<RE::TESObjectARMO>()) { ++g_failures; return false; }
        RemoveItemArgs args;
        args.count = a_count;
        if (!PackAs(args.item, a_item, "Form") || !PackAs(args.container, a_to, "ObjectReference")) { ++g_failures; return false; }
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;

        const bool ok = vm->DispatchMethodCall2(handle, "ObjectReference", "RemoveItem", &args, callback);
        if (ok) ++g_dispatches;
        else    ++g_failures;
        return ok;
    }

    bool DispatchTradeRun(RE::TESForm* a_quest, std::int32_t a_token) {
        if (!a_quest) { ++g_failures; return false; }
        auto* vm = VM();
        if (!vm) { ++g_failures; return false; }

        // The handle is the QUEST's; MFO_Trade is bound to it via VMAD, so the
        // custom-class method resolves against a real script instance (unlike the
        // vanilla-class calls above, which need no bound script).
        RE::VMHandle handle{};
        if (!HandleFor(a_quest, handle)) { ++g_failures; return false; }

        std::unique_ptr<RE::BSScript::IFunctionArguments> args{
            RE::MakeFunctionArguments(std::move(a_token)) };
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;

        const bool ok = vm->DispatchMethodCall2(handle, "MFO_Trade", "RunTrade",
                                                args.get(), callback);
        if (ok) ++g_dispatches;
        else    ++g_failures;
        return ok;
    }

    std::uint32_t Dispatches() { return g_dispatches.load(); }
    std::uint32_t Failures()   { return g_failures.load(); }

    void ClearTransientState() {
        g_dispatches = 0;
        g_failures   = 0;
    }

}
