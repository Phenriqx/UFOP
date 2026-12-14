#ifndef GI_FUNCTIONAL_TESTS_HPP
#define GI_FUNCTIONAL_TESTS_HPP

struct TestFixture;

void testReceipt(TestFixture& fixture);
void testWithdrawal(TestFixture& fixture);
void testAdjustmentAndQuery(TestFixture& fixture);

void testReceiptIndependently();
void testWithdrawalIndependently();
void testAdjustmentIndependently();

#endif
