/*
 * Configuration library
 *
 * Copyright (C) 2026 Eduard Ghergu, PhD <eduard.ghergu@professional-programmer.com>
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// Primary module interface unit. Each type lives in its own partition
// file; this unit only re-exports them, so a consumer still writes one
// import configuration; and sees exactly the interface it saw before.

export module configuration;

export import :error;
export import :field;
export import :json;
export import :bind;
export import :document;
