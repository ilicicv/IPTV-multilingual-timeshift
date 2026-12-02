# Process log

Activity log of the work on this project with an LLM assistant: what was done in each iteration, how it was checked and what it produced. The decisions themselves are in `spec/decisions.md`; the documents produced are listed in `spec/00-overview.md`.

Every iteration followed the same working rules: the architecture follows the course material (layers Applications, Middleware / AL, Platform / PAL / OS, Drivers / HAL; signal paths; producer–consumer; asynchronous commands and events; platform adaptation); open questions were asked one at a time with options A/B/C and their pros and cons; nothing was written to the documents before the choice was confirmed.

## Iteration 1: Brief and working rules

The project task (M12, variant Linux + Web), the expected outputs (specification, design, test specification, handoff for later code generation) and the working rules were set. The repository structure (`spec/`, `design/`, `research/`) was created.

## Iteration 2: Decision log by topic

Decisions were collected topic by topic: system boundary, architecture and runtime, stream delivery (RTSP, RTP), CAS, timeshift, playback states, service list, EPG, info banner, keyboard, errors, threads. The log was then reorganised so that every section is one topic.

## Iteration 3: Specification

Written from the decision log: overview with the system boundary, MVP and the layer mapping; 15 user stories; 24 HLR, 94 FR and 45 TR (atomic, with context); message catalog and key map; traceability matrix US > HLR > FR > TR > ARCH > SC > T.

## Iteration 4: Design

Architecture with 15 modules mapped to the layers, data, metadata and control paths, thread model and state machine; APIs and interfaces of every boundary (`design/api/`); 17 scenarios with error flows; sequence and state diagrams; test specification with one test per FR and a demonstration test.

## Iteration 5: Feasibility checks (spikes)

Throwaway scripts checked the risky assumptions on the development machine: transparent WebKitGTK over GStreamer video in one window, two application sources with pause, flush and resume, descrambling speed. One check found an error in the design (video and audio need one common timestamp base), which was then corrected in the DEMUX API. Results are in the handoff, section 9.

## Iteration 6: Software DEMUX as a separate component

Following the course material, demultiplexing was moved out of the DTV SDK into one software DEMUX in Platform / PAL / OS (live input: record channel and section filters; playback input: PID channels, PES, PTS/DTS). All documents, diagrams and the decision log were aligned; superseded decisions were removed.

## Iteration 7: Consistency reviews

Several review rounds over all files, each listing findings and fixing them. Examples: diagram arrows that did not match the text (DEMUX → Media Player `append`); missing CA control participant in SQ-02 and SQ-07; inexact `process_ecm` results in SQ-03; who calls `init` of the CA SDK; `ecm_timeout` counted from the PMT; sharing of the control word between threads without a lock; `reset` versus `clear_cw`; end of the buffer during a stream interruption; leftovers of the old full-CAS model removed from the decision log; ST-01 split into three small state diagrams; state diagrams placed before the sequences; data path completed with the standard and data type of every step; module interactions layered down to Drivers / HAL; eight non-atomic FRs split into two (new FR-95 to FR-102 with their tests; the demonstration renamed T-DEMO). Added afterwards: a channel change time requirement (FR-103 with T-103), an overview of the non-functional requirements and a verification plan.

## Iteration 8: Automated checks

Scripts checked the documents after every review round: every ID reference exists; the traceability matrix matches the requirements, scenarios and tests; every operation and event in the sequences exists in the APIs; every error code is in the catalog; every log record used by a test exists; tables have the right number of columns; no decision IDs in the specification and design; no course labels in the documents.

## Iteration 9: Handoff and submission PDF

Handoff draft 1, then draft 2 with a table of the main changes, then the final `HANDOFF.md`. The submission PDF is built from the Markdown documents (specification, design, APIs and log format as Appendix A, feasibility checks as Appendix B) with rendered diagrams and a table of contents; the PDF was reviewed page by page and the rendering was corrected (diagram size, cut labels, page numbers in the contents).
