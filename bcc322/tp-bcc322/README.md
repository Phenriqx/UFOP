# GestaoInteligente

GestaoInteligente helps small and medium-sized building-material stores in Ouro
Preto and the Inconfidentes region of Minas Gerais keep accurate stock records,
respond to quotation requests faster, and use sales and inventory data to make
better purchasing and financial decisions.

This is an academic project for the Software Engineering I course at the
Federal University of Ouro Preto (UFOP).

## Planned use cases

| Role | What they do |
| --- | --- |
| Salesperson | Check stock, register customers, and send PDF quotations by WhatsApp or email. Convert accepted quotations into sales. A sale reduces stock, and cancelling it restores the quantities. |
| Stock clerk | Record receipts, withdrawals, and losses. Reconcile the recorded balance with a physical count, review movement history, and check low-stock alerts. |
| Store manager | Track bills and payments, export data for accounting, and use cash-flow reports, ABC analysis, and seasonal demand forecasts to plan replenishment. |
| System administrator | Manage users, permissions, and integrations. Run or restore backups and review the audit trail. |

## What works today

This repository implements **RF01 (inventory management)** as a C++17 library
with a Qt 6 desktop demo. Look up products by code or name, record receipts and
withdrawals, or adjust the balance with a reason when a physical count differs.
The demo uses sample products and simulated user roles. Closing it clears its
inventory changes. The [persistent desktop application](integration/README.md)
stores the stock catalog, balances and movement history in SQLite. It also stores
quotation request, PDF issue and first-send times. Draft items, customer
registrations and prices last for the application session.

## Run the demo

Run `make run_gui` from the project root with Qt 6 installed, or `make run` for
the terminal demo. On Windows, use `mingw32-make`. See the
[desktop setup guide](gui/README.md) for prerequisites and a walkthrough.

Run `make test` for the API, persistence, and desktop controller tests. Run
`make test-all` to also execute the shared-library acceptance tests and the Qt
widget tests (requires Qt 6). On Windows, use `mingw32-make` instead of `make`;
see the desktop setup guide for the matching Qt/MinGW toolchain.

## References

The product scope follows the *GestaoInteligente Software Requirements
Specification*, version 4.0 (October 15, 2026). For implementation details,
see the [architecture decisions](ARCHITECTURE_DECISIONS.md) and generate the
API reference with `make docs` (requires Doxygen and Graphviz).
