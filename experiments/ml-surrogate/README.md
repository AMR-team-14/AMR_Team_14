# ML surrogate and tree search benchmark

Runs once per relevant push to the benchmark branch. The workflow reads historical data already published in this repository and returns the report as an Actions artifact. The evaluator and starting reference are fetched at run time from public `jsm` commit `443d9e041847dc86448ad1c1ca8b37db77ddd250`.

For each of the five Cases, select 10,000 train, 500 validation and 500 test designs, with all matching structural signatures assigned to one partition globally. Test signatures exclude the earlier local benchmark's deterministic holdout bucket. Train uses 32 fresh seeds, validation uses a separate 128, and test uses a separate 500 plus five for the quick comparator. The historical pipeline scans the archived summaries and retains bounded, diverse representatives per tree family. Old per-seed averages train a Case 1 auxiliary prediction and stay separate from the pooled-cost targets. The report includes how many historical representatives were usable.

The validation set selects model settings, risk weight and the best of three training configurations. Test compares cost error on common feasible designs, rejection estimates, top-ten recall and prediction times. From three fixed structures per Case, each evaluator drives the same 10 rounds of 20 unique neighbors. Each search's top three and the saved robust reference receive 500 untouched final seeds. Reported best-of-finalists and each search's preselected winner are both available in the JSON.

To score one submission after downloading the model artifact from your own run, run `python experiments/ml-surrogate/predict.py selected.joblib 2 answer.csv`. It returns the estimated cost and rejected-seed fraction.
