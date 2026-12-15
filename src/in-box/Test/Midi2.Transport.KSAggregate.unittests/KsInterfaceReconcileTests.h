// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The header-only comparison the KS and KS aggregate transports make after the PC resumes:
// which tracked interfaces are gone, and which present ones are new. No driver, service or
// device is needed.
class KsInterfaceReconcileTests
    : public WEX::TestClass<KsInterfaceReconcileTests>
{
public:

    BEGIN_TEST_CLASS(KsInterfaceReconcileTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TestPlanRemovesOnlyInterfacesThatAreGone);
    TEST_METHOD(TestPlanAddsOnlyInterfacesNotTracked);
    TEST_METHOD(TestPlanLeavesMatchingInterfacesAloneIgnoringCase);
    TEST_METHOD(TestPlanIsEmptyOnceApplied);
    TEST_METHOD(TestChangeLogReportsOnlyChangesAfterTheQuery);
};
